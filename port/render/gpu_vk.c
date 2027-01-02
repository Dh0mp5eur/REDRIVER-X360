/* gpu.h on Vulkan 1.0, for the Xbox 360 (vulkan4xenon) and for a PC without a window (a software
 * Vulkan, HOST_VK), so that the console's renderer and shaders can be looked at on a PC first.
 * The set-up, the frame slots and the copies come from the Driver 2 port's render_vk.cpp, itself
 * after ctr360 (GPL-3.0).
 *
 * - Two frame slots, each with its command buffer, vertices, constants and upload rows. The CPU
 *   records one while the GPU draws the other; when a slot's room runs out, it is submitted and the
 *   next one goes on.
 * - vulkan4xenon's occlusion queries say whether anything was rasterized, hidden or not, which is no
 *   use for the sun. The pixels to count are marked in the frame's alpha instead, which nothing else
 *   writes, and the marks are read back later without waiting.
 * - Uploads: textures from cached memory, as the console's CPU copies them; frames and pictures from
 *   the GPU's, 4 KB aligned, which its GPU draws. A texture not drawn yet in the slot goes in a command
 *   buffer of its own, before the drawing: in the middle it would cut the frame's pass in two.
 * - In the game 4 samples a pixel, averaged at the end of the pass into the frame, which is all the
 *   rest sees. There is one image of samples for both frames: one that is not cleared first, or that was
 *   written into, is drawn back into it (fill_samples). On the console the pass is then drawn in 3
 *   bands, and one begun again finds one colour and one depth a pixel. Off with a file NOMSAA.TXT in
 *   the game's folder. */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include "gpu.h"
#include "glide_shaders.h"

#ifndef VK_WHOLE_SIZE
#define VK_WHOLE_SIZE (~0ull)
#endif

enum
{
	SLOTS = 2,
	VERTEX_BYTES = 6 * 1024 * 1024,		/* a slot's */
	BOUND_BYTES = VERTEX_BYTES / sizeof(GpuVertex) * 16,
	CONSTANT_BYTES = 1024 * 1024,
	TEXEL_BYTES = 4 * 1024 * 1024,		/* 32 textures */
	TEXTURE_BYTES = GPU_TEXTURE_SIZE * GPU_TEXTURE_SIZE * 2,
	ANISOTROPY = 4,
#ifdef HOST_VK
	MAX_W = 2560, MAX_H = 1440,			/* four pixels for one, to compare with */
	UPLOAD_BYTES = 32 * 1024 * 1024,
#else
	MAX_W = 1920, MAX_H = 1080,
	UPLOAD_BYTES = 8 * 1024 * 1024,		/* two frames at 1280x720 */
#endif
	PICTURE_W = 640, PICTURE_H = 512,	/* the largest gpu_draw_picture */
	SETS_PER_POOL = 256, MAX_POOLS = 64,
	PIPELINES = 1024
};
#define FRAME_FORMAT VK_FORMAT_B8G8R8A8_UNORM	/* 0x00RRGGBB from its lowest byte, and the display's */
#define DEPTH_FORMAT VK_FORMAT_D24_UNORM_S8_UINT
#define SAMPLES VK_SAMPLE_COUNT_4_BIT

/* With the depth buffer; without; with it and several samples, averaged; the samples alone */
enum { PASS_FRAME, PASS_COLOUR, PASS_SAMPLED, PASS_SAMPLES, PASS_KINDS };
#define HAS_DEPTH(kind) ((kind) == PASS_FRAME || (kind) == PASS_SAMPLED)
#define HAS_SAMPLES(kind) ((kind) >= PASS_SAMPLED)
enum { SHADER_MARK = 96, SHADER_COPY, SHADERS };
#define HAS_BOUNDS(shader) ((shader) >= 48 && (shader) < SHADER_MARK)	/* textured, with several samples */
enum { LOAD, CLEAR };

typedef struct { VkBuffer buffer; VkDeviceMemory memory; unsigned char *map; } Buffer;
typedef struct
{
	VkImage image; VkDeviceMemory memory; VkImageView view; VkFramebuffer framebuffer; VkImageLayout layout;
	VkDescriptorSet set[4];				/* by filter, made when first used */
	int pool[4];
	unsigned w, h; int kind, levels, wide;
	unsigned drawn;						/* a texture: the recording that last drew with it */
} Target;
typedef struct { VkCommandBuffer cmd, early; VkFence fence; int has_early, pending, counting, count_area; } Slot;
typedef struct { float view[4], fog[4], fade[4]; float alpha_ref, solid, unused[2]; int lamps, unused2[3]; } Push;
typedef struct { unsigned key; VkPipeline pipeline; } Pipeline;

static struct
{
	VkInstance instance; VkPhysicalDevice physical; VkDevice device; VkQueue queue;
	VkCommandPool command_pool;
	VkRenderPass passes[PASS_KINDS][2][2];	/* colour, depth: loaded or cleared */
	VkDescriptorSetLayout image_layout, constant_layout; VkPipelineLayout layout;
	VkDescriptorPool pools[MAX_POOLS]; int pool_used[MAX_POOLS];
	VkDescriptorPool constant_pool; VkDescriptorSet constants;
	VkSampler samplers[4], level_samplers[4], edge_samplers[4];	/* level_samplers: only 3 */
	VkShaderModule vertex[3], fragment[SHADERS];
	Pipeline pipelines[PIPELINES]; int pipeline_count;
	Buffer vertices, bounds, constant_buffer, uploads, texels, count_buffer, screen_buffer;
	Slot slots[SLOTS]; unsigned slot;
	VkQueryPool clocks; float clock_ns;	/* a slot's start and end on the GPU; none if it can't tell */
	unsigned vertex_cursor, bound_cursor, constant_cursor, upload_cursor, texel_cursor;
	int recording, anisotropy; unsigned recordings;

	Target frames[2], swap[3], back, picture; unsigned swap_count;
	VkImage depth; VkDeviceMemory depth_memory; VkImageView depth_view;
	Target samples, *sampled;			/* the frame they hold, if any */
	Target textures[GPU_MAX_TEXTURES]; int texture_top, texture_count, idle;
	Target black;						/* no texture */

	Target *pass;						/* being recorded */
	int clear_colour[2], clear_depth; float clear_rgb[2][3], clear_z;	/* what the next pass starts with */
	VkPipeline bound_pipeline; VkDescriptorSet bound_set; unsigned bound_vertices; Push push;
	int push_valid, constants_valid, clip_valid; VkRect2D clip;

	float fog[64][4], lamps[2 * GPU_MAX_LAMPS][4]; int lamp_count;
	int fog_new, lamps_new; uint32_t fog_offset, lamp_offset;

	int marked, mark_frame, mark_rect[4], back_wanted, back_area, counted;
	Target *shown;
#ifndef HOST_VK
	VkSurfaceKHR surface; VkSwapchainKHR swapchain; VkFence acquire_fence;
#endif
} v;

static struct { unsigned frames, draws, triangles, passes, uploads, textures, submits, reads, wait_us, acquire_us, submit_us, submit_most, pipeline_us, gpu_us, gpu_most, gpu_now; unsigned long long bounds_ns; } s_stats;

static unsigned long long nanoseconds(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000000ull + now.tv_nsec;
}

static unsigned microseconds(void) { return (unsigned)(nanoseconds() / 1000); }

static void check(VkResult result, const char *call)
{
	if (result == VK_SUCCESS)
		return;
	printf("[render] %s failed: %d\n", call, (int)result);
	exit(1);
}
#define VK(call) check((call), #call)

/* ------------------------------------------------------------------ set-up */

static unsigned memory_type(unsigned bits, VkMemoryPropertyFlags wanted)
{
	VkPhysicalDeviceMemoryProperties memory;

	vkGetPhysicalDeviceMemoryProperties(v.physical, &memory);
	for (unsigned i = 0; i < memory.memoryTypeCount; i++)
		if ((bits >> i & 1) && (memory.memoryTypes[i].propertyFlags & wanted) == wanted)
			return i;
	printf("[render] no memory type for %x\n", (unsigned)wanted);
	exit(1);
}

/* cached: for the CPU to read or copy; else the GPU's memory, write only. */
static void create_buffer(Buffer *b, unsigned bytes, VkBufferUsageFlags usage, int cached)
{
	VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	VkMemoryAllocateInfo allocate = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	VkMemoryRequirements need;

	info.size = bytes; info.usage = usage;
	VK(vkCreateBuffer(v.device, &info, 0, &b->buffer));
	vkGetBufferMemoryRequirements(v.device, b->buffer, &need);
	allocate.allocationSize = need.size;
	allocate.memoryTypeIndex = memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
		VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | (cached ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0));
	VK(vkAllocateMemory(v.device, &allocate, 0, &b->memory));
	VK(vkBindBufferMemory(v.device, b->buffer, b->memory, 0));
	VK(vkMapMemory(v.device, b->memory, 0, VK_WHOLE_SIZE, 0, (void **)&b->map));
}

static VkImageView create_view(VkImage image, VkFormat format, VkImageAspectFlags aspect, int levels)
{
	VkImageViewCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	VkImageView view;

	info.image = image; info.viewType = VK_IMAGE_VIEW_TYPE_2D; info.format = format;
	info.subresourceRange.aspectMask = aspect;
	info.subresourceRange.levelCount = levels; info.subresourceRange.layerCount = 1;
	VK(vkCreateImageView(v.device, &info, 0, &view));
	return view;
}

static VkImage create_image(unsigned w, unsigned h, VkFormat format, VkImageUsageFlags usage, int levels, VkSampleCountFlagBits samples, VkDeviceMemory *memory)
{
	VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	VkMemoryAllocateInfo allocate = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	VkMemoryRequirements need;
	VkImage image;

	info.imageType = VK_IMAGE_TYPE_2D; info.format = format;
	info.extent.width = w; info.extent.height = h; info.extent.depth = 1;
	info.mipLevels = levels; info.arrayLayers = 1; info.samples = samples;
	info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = usage;
	VK(vkCreateImage(v.device, &info, 0, &image));
	vkGetImageMemoryRequirements(v.device, image, &need);
	allocate.allocationSize = need.size; allocate.memoryTypeIndex = memory_type(need.memoryTypeBits, 0);
	VK(vkAllocateMemory(v.device, &allocate, 0, memory));
	VK(vkBindImageMemory(v.device, image, *memory, 0));
	return image;
}

static void create_framebuffer(Target *t)
{
	VkImageView views[3] = { t->kind == PASS_SAMPLED ? v.samples.view : t->view, v.depth_view, t->view };
	VkFramebufferCreateInfo info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

	info.renderPass = v.passes[t->kind][LOAD][LOAD];
	info.attachmentCount = t->kind == PASS_SAMPLED ? 3 : t->kind == PASS_FRAME ? 2 : 1; info.pAttachments = views;
	info.width = t->w; info.height = t->h; info.layers = 1;
	VK(vkCreateFramebuffer(v.device, &info, 0, &t->framebuffer));
}

static void create_target(Target *t, unsigned w, unsigned h, int kind, VkFormat format, int drawn)
{
	const int levels = t->levels > 1 ? t->levels : 1, wide = t->wide;	/* set before for a texture */

	memset(t, 0, sizeof(*t));
	t->w = w; t->h = h; t->kind = kind; t->levels = levels; t->wide = wide;
	if (kind == PASS_SAMPLES)
		t->image = create_image(w, h, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 1, SAMPLES, &t->memory);
	else
		t->image = create_image(w, h, format, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
			(drawn ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0), levels, VK_SAMPLE_COUNT_1_BIT, &t->memory);
	t->view = create_view(t->image, format, VK_IMAGE_ASPECT_COLOR_BIT, levels);
	if (drawn)
		create_framebuffer(t);
}

static void destroy_target(Target *t)
{
	if (!t->image)
		return;
	for (int i = 0; i < 4; i++)
		if (t->set[i])
		{
			VK(vkFreeDescriptorSets(v.device, v.pools[t->pool[i]], 1, &t->set[i]));
			v.pool_used[t->pool[i]]--;
		}
	if (t->framebuffer)
		vkDestroyFramebuffer(v.device, t->framebuffer, 0);
	vkDestroyImageView(v.device, t->view, 0);
	vkDestroyImage(v.device, t->image, 0);
	vkFreeMemory(v.device, t->memory, 0);
	memset(t, 0, sizeof(*t));
}

/* Textures repeat, as OpenGL's do when nothing is asked; pictures stop at their edges. */
static VkDescriptorSet image_set(Target *t, int smooth, int edge)
{
	VkDescriptorImageInfo image = { (edge ? v.edge_samplers : t->levels > 1 && smooth == 3 ? v.level_samplers : v.samplers)[smooth], t->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
	VkDescriptorSetAllocateInfo allocate = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
	VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	int i = 0;

	if (t->set[smooth])
		return t->set[smooth];
	while (i < MAX_POOLS && v.pools[i] && v.pool_used[i] == SETS_PER_POOL)
		i++;
	if (i == MAX_POOLS)
		check(VK_ERROR_OUT_OF_HOST_MEMORY, "image_set");
	if (!v.pools[i])
	{
		VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SETS_PER_POOL };
		VkDescriptorPoolCreateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };

		info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
		info.maxSets = SETS_PER_POOL; info.poolSizeCount = 1; info.pPoolSizes = &size;
		VK(vkCreateDescriptorPool(v.device, &info, 0, &v.pools[i]));
	}
	allocate.descriptorPool = v.pools[i]; allocate.descriptorSetCount = 1; allocate.pSetLayouts = &v.image_layout;
	VK(vkAllocateDescriptorSets(v.device, &allocate, &t->set[smooth]));
	v.pool_used[i]++; t->pool[smooth] = i;
	write.dstSet = t->set[smooth]; write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; write.pImageInfo = &image;
	vkUpdateDescriptorSets(v.device, 1, &write, 0, 0);
	return t->set[smooth];
}

static void create_passes(void)
{
	for (int i = 0; i < PASS_KINDS * 4; i++)
	{
		const int kind = i / 4, colour = i / 2 % 2, depth = i % 2;
		VkAttachmentDescription at[3] = { { 0 } };
		VkAttachmentReference colour_ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
		VkAttachmentReference depth_ref = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
		VkAttachmentReference average = { 2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
		VkSubpassDescription subpass = { 0 };
		VkRenderPassCreateInfo info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

		at[0].format = FRAME_FORMAT; at[1].format = DEPTH_FORMAT;
		at[0].samples = at[1].samples = HAS_SAMPLES(kind) ? SAMPLES : VK_SAMPLE_COUNT_1_BIT;
		at[0].loadOp = colour ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
		at[1].loadOp = at[1].stencilLoadOp = depth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
		at[0].storeOp = at[1].storeOp = at[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
		at[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; at[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		at[0].initialLayout = at[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		at[1].initialLayout = depth ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		at[2] = at[0]; at[2].samples = VK_SAMPLE_COUNT_1_BIT; at[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		subpass.pResolveAttachments = kind == PASS_SAMPLED ? &average : 0;
		subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
		subpass.colorAttachmentCount = 1; subpass.pColorAttachments = &colour_ref;
		subpass.pDepthStencilAttachment = HAS_DEPTH(kind) ? &depth_ref : 0;
		info.attachmentCount = kind == PASS_SAMPLED ? 3 : kind == PASS_FRAME ? 2 : 1; info.pAttachments = at;
		info.subpassCount = 1; info.pSubpasses = &subpass;
		VK(vkCreateRenderPass(v.device, &info, 0, &v.passes[kind][colour][depth]));
	}
}

static VkShaderModule create_shader(const uint32_t *code, unsigned bytes)
{
	VkShaderModuleCreateInfo info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
	VkShaderModule module;

	info.codeSize = bytes; info.pCode = code;
	VK(vkCreateShaderModule(v.device, &info, 0, &module));
	return module;
}

/* shader: into glide_fragments, or SHADER_MARK, SHADER_COPY. For SHADER_MARK, blend: 1 marks, 0 unmarks. */
static unsigned pipeline_key(int kind, int shader, int blend, int cull, int lines, int test, int write, int func)
{
	return 1u << 31 | kind << 20 | shader << 12 | blend << 9 | cull << 7 | lines << 6 | test << 5 | write << 4 | func;
}

static VkPipeline pipeline(unsigned key)
{
	static const VkBlendFactor factors[GPU_BLENDS][2] = {
		{ VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO }, { VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE },
		{ VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE }, { VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR },
		{ VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR },
		{ VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA } };
	static const VkCullModeFlags culls[3] = { VK_CULL_MODE_NONE, VK_CULL_MODE_BACK_BIT, VK_CULL_MODE_FRONT_BIT };
	const int kind = key >> 20 & 3, shader = key >> 12 & 127, blend = key >> 9 & 7, quad = shader == SHADER_COPY;
	unsigned at = key * 2654435761u % PIPELINES;

	for (; v.pipelines[at].key; at = (at + 1) % PIPELINES)
		if (v.pipelines[at].key == key)
			return v.pipelines[at].pipeline;
	if (++v.pipeline_count == PIPELINES)
		check(VK_ERROR_OUT_OF_HOST_MEMORY, "pipeline");
	v.pipelines[at].key = key;

	VkPipelineShaderStageCreateInfo stages[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
		{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } };
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT; stages[0].module = v.vertex[quad ? 1 : HAS_BOUNDS(shader) ? 2 : 0];
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; stages[1].module = v.fragment[shader];
	stages[0].pName = stages[1].pName = "main";

	const VkVertexInputBindingDescription bindings[2] = { { 0, quad ? 16 : sizeof(GpuVertex), VK_VERTEX_INPUT_RATE_VERTEX }, { 1, 16, VK_VERTEX_INPUT_RATE_VERTEX } };
	const int bounds = HAS_BOUNDS(shader);
	const VkVertexInputAttributeDescription attributes[5] = {
		{ 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0 },
		{ 1, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(GpuVertex, rgba) },
		{ 2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(GpuVertex, u) },
		{ 3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GpuVertex, lx) },
		{ 4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0 } };
	VkPipelineVertexInputStateCreateInfo input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
	input.vertexBindingDescriptionCount = 1 + bounds; input.pVertexBindingDescriptions = bindings;
	input.vertexAttributeDescriptionCount = quad ? 1 : 4 + bounds; input.pVertexAttributeDescriptions = attributes;
	VkPipelineInputAssemblyStateCreateInfo assembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
	assembly.topology = quad ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP :
		key >> 6 & 1 ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
	viewport.viewportCount = viewport.scissorCount = 1;
	/* OpenGL's counter-clockwise goes by y up: with y down, the same numbers turn the other way. */
	VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
	raster.lineWidth = 1; raster.cullMode = culls[key >> 7 & 3]; raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
	VkPipelineMultisampleStateCreateInfo samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
	samples.rasterizationSamples = HAS_SAMPLES(kind) ? SAMPLES : VK_SAMPLE_COUNT_1_BIT;
	VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
	ds.depthTestEnable = key >> 5 & 1; ds.depthWriteEnable = key >> 4 & 1; ds.depthCompareOp = key & 7;

	const VkColorComponentFlags rgb = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
	VkPipelineColorBlendAttachmentState colour = { 0 };
	if (shader == SHADER_MARK)
	{
		colour.colorWriteMask = VK_COLOR_COMPONENT_A_BIT; colour.blendEnable = !blend;
		colour.srcColorBlendFactor = colour.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
	}
	else
	{
		colour.colorWriteMask = HAS_DEPTH(kind) ? rgb : rgb | VK_COLOR_COMPONENT_A_BIT;
		colour.blendEnable = blend != GPU_BLEND_OFF;
		colour.srcColorBlendFactor = factors[blend][0]; colour.dstColorBlendFactor = factors[blend][1];
	}
	colour.srcAlphaBlendFactor = colour.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
	VkPipelineColorBlendStateCreateInfo blending = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	blending.attachmentCount = 1; blending.pAttachments = &colour;

	const VkDynamicState states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	dynamic.dynamicStateCount = 2; dynamic.pDynamicStates = states;
	VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
	info.stageCount = 2; info.pStages = stages; info.pVertexInputState = &input; info.pInputAssemblyState = &assembly;
	info.pViewportState = &viewport; info.pRasterizationState = &raster; info.pMultisampleState = &samples;
	info.pDepthStencilState = &ds; info.pColorBlendState = &blending; info.pDynamicState = &dynamic;
	info.layout = v.layout; info.renderPass = v.passes[kind][LOAD][LOAD];
	const unsigned from = microseconds();
	VK(vkCreateGraphicsPipelines(v.device, VK_NULL_HANDLE, 1, &info, 0, &v.pipelines[at].pipeline));
	s_stats.pipeline_us += microseconds() - from;
	return v.pipelines[at].pipeline;
}

/* --------------------------------------------------------------- recording */

static VkCommandBuffer cmd(void) { return v.slots[v.slot].cmd; }

static void end_pass(void)
{
	if (v.pass)
		vkCmdEndRenderPass(cmd());
	v.pass = NULL;
}

static void set_layout(Target *t, VkImageLayout layout);

/* Waits until the GPU has finished what the slot last held, and counts the marks it copied. */
static void wait_slot(Slot *s, const unsigned char *pixels)
{
	unsigned from;

	if (!s->pending)
		return;
	from = microseconds();
	VK(vkWaitForFences(v.device, 1, &s->fence, VK_TRUE, UINT64_MAX));
	s_stats.wait_us += microseconds() - from;
	VK(vkResetFences(v.device, 1, &s->fence));
	s->pending = 0;
	if (v.clocks)
	{
		uint64_t at[2] = { 0, 0 };

		if (vkGetQueryPoolResults(v.device, v.clocks, (unsigned)(s - v.slots) * 2, 2, sizeof(at), at, sizeof(at[0]),
			VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && at[1] > at[0])
			s_stats.gpu_now += (unsigned)((double)(at[1] - at[0]) * v.clock_ns / 1000);
	}
	if (s->counting)
	{
		/* the share of each pixel's samples that passed: with one, 0 or 255 */
		unsigned sum = 0;

		for (int y = 0; y < s->count_area >> 8; y++)
			for (int x = 0; x < (s->count_area & 255); x++)
				sum += pixels[(y * GPU_COUNT_SIZE + x) * 4 + 3];
		v.counted = (sum + 127) / 255;
		s->counting = 0;
	}
}

static void begin_commands(void)
{
	Slot *s = &v.slots[v.slot];
	const unsigned count_offset = v.slot * GPU_COUNT_SIZE * GPU_COUNT_SIZE * 4;
	VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };

	if (v.recording)
		return;
	wait_slot(s, v.count_buffer.map + count_offset);
	VK(vkResetCommandBuffer(s->cmd, 0));
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	VK(vkBeginCommandBuffer(s->cmd, &begin));
	if (v.clocks)
	{
		vkCmdResetQueryPool(s->cmd, v.clocks, v.slot * 2, 2);
		vkCmdWriteTimestamp(s->cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, v.clocks, v.slot * 2);
	}
	v.recording = 1; v.pass = NULL; v.recordings++;
	v.vertex_cursor = v.bound_cursor = v.constant_cursor = v.upload_cursor = v.texel_cursor = 0;
	v.bound_pipeline = 0; v.bound_set = 0; v.bound_vertices = ~0u;
	v.push_valid = v.constants_valid = v.clip_valid = 0;
	v.fog_new = v.lamps_new = 1;

	if (v.back_wanted == 1)
	{
		/* Drawn by the slot before, so that this copy hardly waits for the GPU. */
		VkBufferImageCopy region = { 0 };

		v.back_wanted = 0; s->counting = 1; s->count_area = v.back_area;
		set_layout(&v.back, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		region.bufferOffset = count_offset;
		region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; region.imageSubresource.layerCount = 1;
		region.imageExtent.width = region.imageExtent.height = GPU_COUNT_SIZE; region.imageExtent.depth = 1;
		vkCmdCopyImageToBuffer(s->cmd, v.back.image, v.back.layout, v.count_buffer.buffer, 1, &region);
	}
}

/* Hands the slot to the GPU, without waiting, and moves on to the next. */
static void submit(void)
{
	Slot *s = &v.slots[v.slot];
	VkSubmitInfo info = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
	unsigned from;

	if (!v.recording)
		return;
	end_pass();
	if (v.clocks)
		vkCmdWriteTimestamp(s->cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, v.clocks, v.slot * 2 + 1);
	VK(vkEndCommandBuffer(s->cmd));
	if (s->has_early)
		VK(vkEndCommandBuffer(s->early));
	const VkCommandBuffer buffers[2] = { s->early, s->cmd };
	info.commandBufferCount = 1 + s->has_early; info.pCommandBuffers = buffers + !s->has_early;
	s->has_early = 0;
	/* the driver writes the textures here */
	from = microseconds();
	VK(vkQueueSubmit(v.queue, 1, &info, s->fence));
	from = microseconds() - from;
	s_stats.submit_us += from;
	if (from > s_stats.submit_most)
		s_stats.submit_most = from;
	s->pending = 1; v.recording = 0; v.idle = 0;
	v.slot = (v.slot + 1) % SLOTS;
	if (v.back_wanted)
		v.back_wanted--;
	s_stats.submits++;
}

/* Until the GPU has nothing left to do: before memory goes, or to read a picture. */
static void finish(void)
{
	submit();
	if (!v.idle)
		VK(vkQueueWaitIdle(v.queue));
	v.idle = 1;
}

static void change_layout(VkCommandBuffer commands, Target *t, VkImageLayout layout)
{
	VkImageMemoryBarrier barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };

	barrier.srcAccessMask = barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
	barrier.oldLayout = t->layout; barrier.newLayout = layout;
	barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = t->image; barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.levelCount = t->levels; barrier.subresourceRange.layerCount = 1;
	vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, 0, 0, 0, 1, &barrier);
	t->layout = layout;
}

static void set_layout(Target *t, VkImageLayout layout)
{
	if (t->layout == layout)
		return;
	begin_commands();
	end_pass();
	change_layout(cmd(), t, layout);
}

/* Where a texture is to be written: before all the slot draws, unless it has drawn with it as it was. */
static VkCommandBuffer texture_commands(Target *t)
{
	Slot *s = &v.slots[v.slot];
	VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };

	begin_commands();
	if (t->drawn == v.recordings)
	{
		end_pass();
		return s->cmd;
	}
	if (!s->has_early)
	{
		VK(vkResetCommandBuffer(s->early, 0));
		begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		VK(vkBeginCommandBuffer(s->early, &begin));
		s->has_early = 1;
	}
	return s->early;
}

static void fill_samples(Target *t);

/* Draws into t. clear: a target without depth starts black. */
static void begin_pass(Target *t, int clear)
{
	VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
	VkClearValue clears[2] = { { { { 0 } } } };
	int depth = 0;

	begin_commands();
	if (v.pass == t && !clear)
		return;
	end_pass();
	if (t->kind == PASS_SAMPLED)
	{
		if (v.sampled != t && !v.clear_colour[t == &v.frames[1]])
			fill_samples(t);
		set_layout(&v.samples, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		v.sampled = t;
	}
	set_layout(t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	if (HAS_DEPTH(t->kind))
	{
		const int i = t == &v.frames[1];

		clear = v.clear_colour[i]; depth = v.clear_depth;
		for (int j = 0; j < 3; j++)
			clears[0].color.float32[j] = v.clear_rgb[i][j];
		clears[1].depthStencil.depth = v.clear_z;
		v.clear_colour[i] = v.clear_depth = 0;
	}
	begin.renderPass = v.passes[t->kind][clear][depth]; begin.framebuffer = t->framebuffer;
	begin.renderArea.extent.width = t->w; begin.renderArea.extent.height = t->h;
	begin.clearValueCount = HAS_DEPTH(t->kind) ? 2 : 1; begin.pClearValues = clears;
	vkCmdBeginRenderPass(cmd(), &begin, VK_SUBPASS_CONTENTS_INLINE);
	v.pass = t; v.clip_valid = 0;
	s_stats.passes++;
}

/* Room in one of the slot's buffers. The slot that is full goes to the GPU: what was bound is not any more. */
static unsigned room(unsigned *cursor, unsigned bytes, unsigned align, unsigned size)
{
	begin_commands();
	*cursor = (*cursor + align - 1) & ~(align - 1);
	if (*cursor + bytes > size)
	{
		submit();
		begin_commands();
	}
	*cursor += bytes;
	return v.slot * size + *cursor - bytes;
}

static void bind(VkPipeline p, VkDescriptorSet set, unsigned vertices)
{
	VkDeviceSize offset = vertices;

	if (v.bound_pipeline != p)
		vkCmdBindPipeline(cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, v.bound_pipeline = p);
	if (v.bound_set != set)
	{
		vkCmdBindDescriptorSets(cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, v.layout, 0, 1, &set, 0, 0);
		v.bound_set = set;
	}
	if (v.bound_vertices != vertices)
		vkCmdBindVertexBuffers(cmd(), 0, 1, &v.vertices.buffer, &offset);
	v.bound_vertices = vertices;
}

static void set_push(const Push *push)
{
	if (v.push_valid && !memcmp(&v.push, push, sizeof(Push)))
		return;
	v.push = *push; v.push_valid = 1;
	vkCmdPushConstants(cmd(), v.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 16, push);
	vkCmdPushConstants(cmd(), v.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 16, sizeof(Push) - 16, push->fog);
}

static VkRect2D rect2d(int x, int y, int w, int h)
{
	VkRect2D r = { { x, y }, { (uint32_t)w, (uint32_t)h } };
	return r;
}

/* The part of a clip window within the frame */
static VkRect2D clip_rect(const Target *t, const int clip[4])
{
	const int w = t->w, h = t->h;
	int x0 = clip[0] < 0 ? 0 : clip[0] > w ? w : clip[0], y0 = clip[1] < 0 ? 0 : clip[1] > h ? h : clip[1];
	int x1 = clip[0] + clip[2], y1 = clip[1] + clip[3];

	x1 = x1 < x0 ? x0 : x1 > w ? w : x1; y1 = y1 < y0 ? y0 : y1 > h ? h : y1;
	return rect2d(x0, y0, x1 - x0, y1 - y0);
}

/* Copies a part of from, in texels, over a rectangle of to. */
static void draw_quad(Target *to, int clear, int x, int y, int w, int h, Target *from, float sx, float sy, float sw, float sh, int smooth)
{
	const VkRect2D area = rect2d(x, y, w, h);
	const VkViewport viewport = { x, y, w, h, 0, 1 };
	Push push = { { sx / from->w, sy / from->h, sw / from->w, sh / from->h } };

	set_layout(from, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	begin_pass(to, clear);
	bind(pipeline(pipeline_key(to->kind, SHADER_COPY, GPU_BLEND_OFF, 0, 0, 0, 0, VK_COMPARE_OP_ALWAYS)),
		image_set(from, smooth, 1), SLOTS * VERTEX_BYTES);
	set_push(&push);
	vkCmdSetViewport(cmd(), 0, 1, &viewport);
	vkCmdSetScissor(cmd(), 0, 1, &area);
	vkCmdDraw(cmd(), 4, 1, 0, 0);
	v.clip_valid = 0;					/* the next draw sets its own viewport */
}

/* The frame as it is into every sample */
static void fill_samples(Target *t)
{
	draw_quad(&v.samples, 1, 0, 0, t->w, t->h, t, 0, 0, t->w, t->h, 0);
	end_pass();
}

/* ------------------------------------------------------------------- start */

static void create_device(void)
{
#ifdef HOST_VK
	const unsigned extensions = 0;
#else
	const unsigned extensions = 1;
#endif
	const char *instance_extensions[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_DISPLAY_EXTENSION_NAME };
	const char *device_extensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
	VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
	VkInstanceCreateInfo instance = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	VkDeviceCreateInfo device = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	VkPhysicalDeviceFeatures has, wanted = { 0 };
	uint32_t count = 1;
	float priority = 1;
	VkResult found;

	app.pApplicationName = "Driver"; app.apiVersion = VK_API_VERSION_1_0;
	instance.pApplicationInfo = &app;
	instance.enabledExtensionCount = extensions * 2; instance.ppEnabledExtensionNames = instance_extensions;
	VK(vkCreateInstance(&instance, 0, &v.instance));
	found = vkEnumeratePhysicalDevices(v.instance, &count, &v.physical);
	if (!count || (found != VK_SUCCESS && found != VK_INCOMPLETE))
		check(VK_ERROR_INITIALIZATION_FAILED, "vkEnumeratePhysicalDevices");
	queue.queueCount = 1; queue.pQueuePriorities = &priority;
	vkGetPhysicalDeviceFeatures(v.physical, &has);
	v.anisotropy = wanted.samplerAnisotropy = has.samplerAnisotropy;
	device.pEnabledFeatures = &wanted;
	device.queueCreateInfoCount = 1; device.pQueueCreateInfos = &queue;
	device.enabledExtensionCount = extensions; device.ppEnabledExtensionNames = device_extensions;
	VK(vkCreateDevice(v.physical, &device, 0, &v.device));
	vkGetDeviceQueue(v.device, 0, 0, &v.queue);
}

/* The pictures shown: the console's swapchain, or two images to save on a PC. */
static void create_swapchain(void)
{
	VkImage images[3];

#ifdef HOST_VK
	v.swap_count = 2;
	for (unsigned i = 0; i < v.swap_count; i++)
	{
		VkDeviceMemory memory;

		images[i] = create_image(GPU_SCREEN_W, GPU_SCREEN_H, FRAME_FORMAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 1, VK_SAMPLE_COUNT_1_BIT, &memory);
	}
#else
	uint32_t count = 1;
	VkDisplayPropertiesKHR display;
	VkDisplayModePropertiesKHR mode;
	VkDisplaySurfaceCreateInfoKHR surface = { VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR };
	VkSwapchainCreateInfoKHR swap = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
	VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };

	VK(vkGetPhysicalDeviceDisplayPropertiesKHR(v.physical, &count, &display));
	count = 1;
	VK(vkGetDisplayModePropertiesKHR(v.physical, display.display, &count, &mode));
	surface.displayMode = mode.displayMode;
	surface.transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR; surface.alphaMode = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR;
	surface.imageExtent.width = GPU_SCREEN_W; surface.imageExtent.height = GPU_SCREEN_H;
	VK(vkCreateDisplayPlaneSurfaceKHR(v.instance, &surface, 0, &v.surface));
	swap.surface = v.surface; swap.minImageCount = 3;
	swap.imageFormat = FRAME_FORMAT; swap.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
	swap.imageExtent = surface.imageExtent; swap.imageArrayLayers = 1; swap.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	swap.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR; swap.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	swap.presentMode = VK_PRESENT_MODE_FIFO_KHR; swap.clipped = VK_TRUE;
	VK(vkCreateSwapchainKHR(v.device, &swap, 0, &v.swapchain));
	v.swap_count = 3;
	VK(vkGetSwapchainImagesKHR(v.device, v.swapchain, &v.swap_count, images));
	VK(vkCreateFence(v.device, &fence, 0, &v.acquire_fence));
#endif
	for (unsigned i = 0; i < v.swap_count; i++)
	{
		Target *t = &v.swap[i];

		t->image = images[i]; t->w = GPU_SCREEN_W; t->h = GPU_SCREEN_H; t->kind = PASS_COLOUR;
		t->levels = 1;
		t->view = create_view(t->image, FRAME_FORMAT, VK_IMAGE_ASPECT_COLOR_BIT, 1);
		create_framebuffer(t);
	}
}

static void create_layouts(void)
{
	const VkDescriptorSetLayoutBinding image = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, 0 };
	const VkDescriptorSetLayoutBinding constants[2] = {
		{ 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, 0 },
		{ 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, 0 } };
	const VkPushConstantRange ranges[2] = { { VK_SHADER_STAGE_VERTEX_BIT, 0, 16 }, { VK_SHADER_STAGE_FRAGMENT_BIT, 16, sizeof(Push) - 16 } };
	VkDescriptorSetLayoutCreateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 2 };
	VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	VkDescriptorSetAllocateInfo allocate = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
	VkDescriptorBufferInfo buffers[2] = { { v.constant_buffer.buffer, 0, sizeof(v.fog) }, { v.constant_buffer.buffer, 0, sizeof(v.lamps) } };
	VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	VkDescriptorSetLayout sets[2];
	VkSamplerCreateInfo sampler = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };

	set.bindingCount = 1; set.pBindings = &image;
	VK(vkCreateDescriptorSetLayout(v.device, &set, 0, &v.image_layout));
	set.bindingCount = 2; set.pBindings = constants;
	VK(vkCreateDescriptorSetLayout(v.device, &set, 0, &v.constant_layout));
	sets[0] = v.image_layout; sets[1] = v.constant_layout;
	layout.setLayoutCount = 2; layout.pSetLayouts = sets; layout.pushConstantRangeCount = 2; layout.pPushConstantRanges = ranges;
	VK(vkCreatePipelineLayout(v.device, &layout, 0, &v.layout));

	pool.maxSets = 1; pool.poolSizeCount = 1; pool.pPoolSizes = &size;
	VK(vkCreateDescriptorPool(v.device, &pool, 0, &v.constant_pool));
	allocate.descriptorPool = v.constant_pool; allocate.descriptorSetCount = 1; allocate.pSetLayouts = &v.constant_layout;
	VK(vkAllocateDescriptorSets(v.device, &allocate, &v.constants));
	write.dstSet = v.constants; write.descriptorCount = 2;
	write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; write.pBufferInfo = buffers;
	vkUpdateDescriptorSets(v.device, 1, &write, 0, 0);

	for (int i = 0; i < 8; i++)
	{
		sampler.minFilter = i & 1 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
		sampler.magFilter = i & 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
		sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
			i & 4 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
		VK(vkCreateSampler(v.device, &sampler, 0, i & 4 ? &v.edge_samplers[i & 3] : &v.samplers[i]));
	}
	/* The smaller levels, blended; more samples along what is seen at a low angle keep the roads sharp. */
	sampler.minFilter = sampler.magFilter = VK_FILTER_LINEAR; sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
	sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
	sampler.maxLod = GPU_LEVELS - 1;
	sampler.anisotropyEnable = v.anisotropy; sampler.maxAnisotropy = v.anisotropy ? ANISOTROPY : 1;
	VK(vkCreateSampler(v.device, &sampler, 0, &v.level_samplers[3]));
}

static void upload_texture(Target *t, const unsigned short *texels);

/* The time the GPU takes, which nothing else shows as long as it is ready before the CPU */
static void create_clocks(void)
{
	VkPhysicalDeviceProperties device;
	VkQueryPoolCreateInfo info = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };

	vkGetPhysicalDeviceProperties(v.physical, &device);
	info.queryType = VK_QUERY_TYPE_TIMESTAMP; info.queryCount = SLOTS * 2;
	v.clock_ns = device.limits.timestampPeriod;
	if (v.clock_ns <= 0 || vkCreateQueryPool(v.device, &info, 0, &v.clocks) != VK_SUCCESS)
		v.clocks = 0;
}

static void start(void)
{
	static const float strip[4][4] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };
	static unsigned short black[GPU_TEXTURE_SIZE * GPU_TEXTURE_SIZE];
	VkCommandPoolCreateInfo pool = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };

	create_device();
	create_passes();
	pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	VK(vkCreateCommandPool(v.device, &pool, 0, &v.command_pool));
	for (int i = 0; i < SLOTS; i++)
	{
		VkCommandBufferAllocateInfo allocate = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };

		allocate.commandPool = v.command_pool; allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; allocate.commandBufferCount = 1;
		VK(vkAllocateCommandBuffers(v.device, &allocate, &v.slots[i].cmd));
		VK(vkAllocateCommandBuffers(v.device, &allocate, &v.slots[i].early));
		VK(vkCreateFence(v.device, &fence, 0, &v.slots[i].fence));
	}
	create_clocks();
	create_buffer(&v.vertices, SLOTS * VERTEX_BYTES + 64, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, 0);
	create_buffer(&v.bounds, SLOTS * BOUND_BYTES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, 0);
	create_buffer(&v.constant_buffer, SLOTS * CONSTANT_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0);
	create_buffer(&v.uploads, SLOTS * UPLOAD_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0);
	create_buffer(&v.texels, SLOTS * TEXEL_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 1);
	create_buffer(&v.count_buffer, SLOTS * GPU_COUNT_SIZE * GPU_COUNT_SIZE * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1);
	create_buffer(&v.screen_buffer, GPU_SCREEN_W * GPU_SCREEN_H * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1);
	memcpy(v.vertices.map + SLOTS * VERTEX_BYTES, strip, sizeof(strip));
	create_layouts();

	v.vertex[0] = create_shader(glide_vert_spirv, GLIDE_VERT_SPIRV_BYTES);
	v.vertex[1] = create_shader(quad_vert_spirv, QUAD_VERT_SPIRV_BYTES);
	v.vertex[2] = create_shader(glide_bounds_vert_spirv, GLIDE_BOUNDS_VERT_SPIRV_BYTES);
	for (int i = 0; i < 96; i++)
		v.fragment[i] = create_shader(glide_fragments[i].code, glide_fragments[i].bytes);
	v.fragment[SHADER_MARK] = create_shader(mark_frag_spirv, MARK_FRAG_SPIRV_BYTES);
	v.fragment[SHADER_COPY] = create_shader(quad_frag_spirv, QUAD_FRAG_SPIRV_BYTES);

	create_swapchain();
	create_target(&v.back, GPU_COUNT_SIZE, GPU_COUNT_SIZE, PASS_COLOUR, FRAME_FORMAT, 1);
	create_target(&v.picture, PICTURE_W, PICTURE_H, PASS_COLOUR, FRAME_FORMAT, 0);
	create_target(&v.black, GPU_TEXTURE_SIZE, GPU_TEXTURE_SIZE, PASS_COLOUR, VK_FORMAT_A1R5G5B5_UNORM_PACK16, 0);
	for (int i = 0; i < GPU_TEXTURE_SIZE * GPU_TEXTURE_SIZE; i++)
		black[i] = 0x8000;
	upload_texture(&v.black, black);
	v.texture_top = 1;
	printf("[render] Vulkan renderer ready, %dx%d\n", GPU_SCREEN_W, GPU_SCREEN_H);
}

/* ------------------------------------------------------------------ frames */

void gpu_close(void)
{
	if (!v.frames[0].image)
		return;
	finish();
	destroy_target(&v.frames[0]);
	destroy_target(&v.frames[1]);
	destroy_target(&v.samples);
	v.sampled = NULL;
	vkDestroyImageView(v.device, v.depth_view, 0);
	vkDestroyImage(v.device, v.depth, 0);
	vkFreeMemory(v.device, v.depth_memory, 0);
	v.marked = 0;
}

/* Only the game's own picture: the menus and the videos are 640x480, and drawn by the CPU. */
static int wants_samples(int width)
{
	FILE *off;

	if (width <= 640)
		return 0;
	off = fopen("NOMSAA.TXT", "rb");
	if (off)
		fclose(off);
	printf("[render] %d samples a pixel\n", off ? 1 : (int)SAMPLES);
	return !off;
}

int gpu_open(int width, int height)
{
	int sampled;

	if (width < 1 || height < 1 || width > MAX_W || height > MAX_H)
		return 0;
	if (!v.device)
		start();
	gpu_close();
	sampled = wants_samples(width);
	v.depth = create_image(width, height, DEPTH_FORMAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 1,
		sampled ? SAMPLES : VK_SAMPLE_COUNT_1_BIT, &v.depth_memory);
	v.depth_view = create_view(v.depth, DEPTH_FORMAT, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 1);
	if (sampled)
		create_target(&v.samples, width, height, PASS_SAMPLES, FRAME_FORMAT, 1);
	for (int i = 0; i < 2; i++)
	{
		create_target(&v.frames[i], width, height, sampled ? PASS_SAMPLED : PASS_FRAME, FRAME_FORMAT, 1);
		v.clear_colour[i] = 1;
		memset(v.clear_rgb[i], 0, sizeof(v.clear_rgb[i]));
	}
	v.clear_depth = 1; v.clear_z = 1;
	return 1;
}

void gpu_clear(int frame, int what, unsigned colour, float depth, const int clip[4])
{
	Target *t = &v.frames[frame];
	const VkRect2D r = clip_rect(t, clip);
	const float rgb[3] = { (colour >> 16 & 255) / 255.0f, (colour >> 8 & 255) / 255.0f, (colour & 255) / 255.0f };

	depth = depth * 0.5f + 0.5f;		/* as glide.vert */
	if (!what || !r.extent.width || !r.extent.height)
		return;
	if (r.extent.width == t->w && r.extent.height == t->h)
	{
		/* All of it: the next pass starts so. */
		if (v.pass && HAS_DEPTH(v.pass->kind))
			end_pass();
		if (what & GPU_CLEAR_COLOUR)
		{
			v.clear_colour[frame] = 1;
			memcpy(v.clear_rgb[frame], rgb, sizeof(rgb));
		}
		if (what & GPU_CLEAR_DEPTH)
		{
			v.clear_depth = 1; v.clear_z = depth;
		}
		return;
	}

	VkClearAttachment clears[2] = { { 0 } };
	VkClearRect area = { r, 0, 1 };
	unsigned count = 0;

	if (what & GPU_CLEAR_COLOUR)
	{
		clears[count].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		memcpy(clears[count++].clearValue.color.float32, rgb, sizeof(rgb));
	}
	if (what & GPU_CLEAR_DEPTH)
	{
		clears[count].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
		clears[count++].clearValue.depthStencil.depth = depth;
	}
	begin_pass(t, 0);
	vkCmdClearAttachments(cmd(), count, clears, 1, &area);
}

static void copy_region(VkBufferImageCopy *region, unsigned offset, unsigned pitch, unsigned w, unsigned h)
{
	memset(region, 0, sizeof(*region));
	region->bufferOffset = offset; region->bufferRowLength = pitch;
	region->imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; region->imageSubresource.layerCount = 1;
	region->imageExtent.width = w; region->imageExtent.height = h; region->imageExtent.depth = 1;
}

/* Rows of 4 byte pixels into an image, as a linear texture's: 4 KB aligned and a multiple of 64 long. */
static void upload_rows(Target *t, const void *rows, unsigned w, unsigned h)
{
	const unsigned pitch = (w + 63) & ~63, offset = room(&v.upload_cursor, pitch * h * 4, 4096, UPLOAD_BYTES);
	VkBufferImageCopy region;

	for (unsigned y = 0; y < h; y++)
		memcpy(v.uploads.map + offset + y * pitch * 4, (const char *)rows + y * w * 4, w * 4);
	set_layout(t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	copy_region(&region, offset, pitch, w, h);
	vkCmdCopyBufferToImage(cmd(), v.uploads.buffer, t->image, t->layout, 1, &region);
	s_stats.uploads++;
}

/* 0x00RRGGBB words from and to B, G, R, 0 bytes */
static unsigned bgrx(unsigned pixel)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
	return __builtin_bswap32(pixel);
#else
	return pixel;
#endif
}

void gpu_write_frame(int frame, const unsigned *pixels)
{
	Target *t = &v.frames[frame];
	unsigned *rows = malloc(t->w * t->h * 4);

	if (!rows)
		return;
	/* The top byte is the alpha: no marks. */
	for (unsigned i = 0; i < t->w * t->h; i++)
		rows[i] = bgrx(pixels[i] & 0xFFFFFF);
	v.clear_colour[frame] = 0;
	if (v.sampled == t)
		v.sampled = NULL;
	upload_rows(t, rows, t->w, t->h);
	free(rows);
}

/* A whole image into screen_buffer */
static void read_image(Target *t)
{
	VkBufferImageCopy region;

	set_layout(t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	begin_commands();
	copy_region(&region, 0, t->w, t->w, t->h);
	vkCmdCopyImageToBuffer(cmd(), t->image, t->layout, v.screen_buffer.buffer, 1, &region);
	finish();
	s_stats.reads++;
}

void gpu_read_frame(int frame, unsigned *pixels)
{
	Target *t = &v.frames[frame];

	if (t->w * t->h > GPU_SCREEN_W * GPU_SCREEN_H)
	{
		memset(pixels, 0, t->w * t->h * 4);
		return;
	}
	if (v.clear_colour[frame])
		begin_pass(t, 0);
	read_image(t);
	for (unsigned i = 0; i < t->w * t->h; i++)
		pixels[i] = bgrx(((unsigned *)v.screen_buffer.map)[i]) & 0xFFFFFF;
}

void gpu_draw_picture(int frame, const unsigned char *bgrx, int width, int height, int x, int y, int w, int h)
{
	if (width > PICTURE_W || height > PICTURE_H)
		return;
	upload_rows(&v.picture, bgrx, width, height);
	/* Half a texel in, or the last row and column blend with what lies beyond the picture. */
	draw_quad(&v.frames[frame], 0, x, y, w, h, &v.picture, 0.5f, 0.5f, width - 1, height - 1, 3);
}

/* ---------------------------------------------------------------- textures */

int gpu_create_texture(void)
{
	int i = 1;

	while (i < v.texture_top && v.textures[i].image)
		i++;
	if (i == GPU_MAX_TEXTURES)
		return 0;
	if (i == v.texture_top)
		v.texture_top++;
	create_target(&v.textures[i], GPU_TEXTURE_SIZE, GPU_TEXTURE_SIZE, PASS_COLOUR, VK_FORMAT_A1R5G5B5_UNORM_PACK16, 0);
	v.texture_count++;
	return i;
}

void gpu_destroy_texture(int texture)
{
	if (texture < 1 || texture >= v.texture_top || !v.textures[texture].image)
		return;
	finish();
	destroy_target(&v.textures[texture]);
	v.texture_count--;
}

/* Another number of levels or format. It waits for the GPU: as a city loads, and once at most for a
 * texture that changes in the game. */
static void remake_texture(Target *t, int levels, int wide)
{
	if (t->levels == levels && t->wide == wide)
		return;
	finish();
	destroy_target(t);
	t->levels = levels; t->wide = wide;
	create_target(t, GPU_TEXTURE_SIZE, GPU_TEXTURE_SIZE, PASS_COLOUR, wide ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_A1R5G5B5_UNORM_PACK16, 0);
}

static void upload_texture(Target *t, const unsigned short *texels)
{
	VkBufferImageCopy region;
	VkCommandBuffer commands;
	unsigned offset;

	remake_texture(t, 1, 0);
	offset = room(&v.texel_cursor, TEXTURE_BYTES, 4096, TEXEL_BYTES);
	commands = texture_commands(t);
	memcpy(v.texels.map + offset, texels, TEXTURE_BYTES);
	change_layout(commands, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	copy_region(&region, offset, GPU_TEXTURE_SIZE, GPU_TEXTURE_SIZE, GPU_TEXTURE_SIZE);
	vkCmdCopyBufferToImage(commands, v.texels.buffer, t->image, t->layout, 1, &region);
	change_layout(commands, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	s_stats.textures++;
}

void gpu_load_texture(int texture, const unsigned short *texels)
{
	if (texture > 0 && texture < v.texture_top && v.textures[texture].image)
		upload_texture(&v.textures[texture], texels);
}

void gpu_load_levels(int texture, int wide, const void *texels)
{
	const unsigned size = wide ? 4 : 2;
	VkBufferImageCopy regions[GPU_LEVELS];
	VkCommandBuffer commands;
	unsigned offset;
	Target *t;

	if (texture < 1 || texture >= v.texture_top || !v.textures[texture].image)
		return;
	t = &v.textures[texture];
	remake_texture(t, GPU_LEVELS, wide);
	offset = room(&v.texel_cursor, GPU_LEVEL_TEXELS * size, 4096, TEXEL_BYTES);
	if (wide)
		for (int i = 0; i < GPU_LEVEL_TEXELS; i++)
			((unsigned *)(v.texels.map + offset))[i] = bgrx(((const unsigned *)texels)[i]);
	else
		memcpy(v.texels.map + offset, texels, GPU_LEVEL_TEXELS * size);
	commands = texture_commands(t);
	change_layout(commands, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	for (int i = 0; i < GPU_LEVELS; i++)
	{
		const unsigned side = GPU_TEXTURE_SIZE >> i;

		copy_region(&regions[i], offset, side, side, side);
		regions[i].imageSubresource.mipLevel = i;
		offset += side * side * size;
	}
	vkCmdCopyBufferToImage(commands, v.texels.buffer, t->image, t->layout, GPU_LEVELS, regions);
	change_layout(commands, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	s_stats.textures++;
}

/* ----------------------------------------------------------------- drawing */

void gpu_set_fog(const float table[64])
{
	for (int i = 0; i < 64; i++)
	{
		v.fog[i][0] = table[i];
		v.fog[i][1] = table[i < 63 ? i + 1 : 63];
	}
	v.fog_new = 1;
}

void gpu_set_lamps(int count, const float position[][4], const float colour[][4])
{
	v.lamp_count = count;
	memcpy(v.lamps, position, count * 16);
	memcpy(v.lamps + GPU_MAX_LAMPS, colour, count * 16);
	v.lamps_new = 1;
}

/* A slot's worth of room is left, or it goes to the GPU and the next one starts. */
static void make_room(unsigned vertex_bytes)
{
	begin_commands();
	if (v.vertex_cursor + vertex_bytes + 64 <= VERTEX_BYTES && v.bound_cursor + vertex_bytes / sizeof(GpuVertex) * 16 + 64 <= BOUND_BYTES && v.constant_cursor + sizeof(v.fog) + sizeof(v.lamps) + 512 <= CONSTANT_BYTES)
		return;
	submit();
	begin_commands();
}

/* The smaller and the larger without a jump: Xenon loses some 25 cycles at each it guesses wrong */
#ifdef __PPC__
static inline float pick(float test, float from_zero, float below)
{
	float r;

	__asm__("fsel %0,%1,%2,%3" : "=f"(r) : "f"(test), "f"(from_zero), "f"(below));
	return r;
}
#else
#define pick(test, from_zero, below) ((test) >= 0 ? (from_zero) : (below))
#endif
static inline float least(float a, float b) { return pick(a - b, b, a); }
static inline float most(float a, float b) { return pick(a - b, a, b); }

/* Each triangle's texture coordinates stay between its corners' (glide.frag), further in by 0.65 of what
 * a pixel takes of the texture at each corner: u / w and 1 / w are straight over the screen. Not left to
 * the shader: the console's fwidth is wrong where two triangles meet.
 * The console's buffer is write-combined memory: volatile keeps the stores in the order of their addresses. In
 * the order the compiler chose, this took 0.36 us a triangle in Los Angeles; in order, 0.19. */
static void bind_bounds(const GpuVertex *vertices, int count)
{
	const VkDeviceSize at = room(&v.bound_cursor, count * 16, 64, BOUND_BYTES);
	volatile float *to = (volatile float *)(v.bounds.map + at);
	const unsigned long long from = nanoseconds();

	for (int i = 0; i + 3 <= count; i += 3, vertices += 3, to += 12)
	{
		const float u0 = vertices[0].u, u1 = vertices[1].u, u2 = vertices[2].u;
		const float v0 = vertices[0].v, v1 = vertices[1].v, v2 = vertices[2].v;
		const float w0 = vertices[0].rhw, w1 = vertices[1].rhw, w2 = vertices[2].rhw;
		const float x0 = vertices[0].x, x1 = vertices[1].x - x0, x2 = vertices[2].x - x0;
		const float y0 = vertices[0].y, y1 = vertices[1].y - y0, y2 = vertices[2].y - y0;
		const float left = least(least(u0, u1), u2), right = most(most(u0, u1), u2);
		const float top = least(least(v0, v1), v2), bottom = most(most(v0, v1), v2);
		const float half_u = (right - left) * 0.5f, half_v = (bottom - top) * 0.5f;
		const float p0 = u0 * w0, p1 = u1 * w1 - p0, p2 = u2 * w2 - p0;
		const float q0 = v0 * w0, q1 = v1 * w1 - q0, q2 = v2 * w2 - q0;
		const float r1 = w1 - w0, r2 = w2 - w0;
		const float ux = p1 * y2 - p2 * y1, uy = p2 * x1 - p1 * x2;
		const float vx = q1 * y2 - q2 * y1, vy = q2 * x1 - q1 * x2;
		const float wx = r1 * y2 - r2 * y1, wy = r2 * x1 - r1 * x2;
		/* 0.65 / area / w at each corner; the area's sign doesn't matter, nor one that covers nothing */
		const float w12 = w1 * w2, by = 0.65f / (most(fabsf(x1 * y2 - x2 * y1), 0.0001f) * w0 * w12);
		const float by0 = by * w12, by1 = by * w0 * w2, by2 = by * w0 * w1;
#define INWARD(c) \
		const float in_u##c = least((fabsf(ux - u##c * wx) + fabsf(uy - u##c * wy)) * by##c, half_u); \
		const float in_v##c = least((fabsf(vx - v##c * wx) + fabsf(vy - v##c * wy)) * by##c, half_v);
		INWARD(0) INWARD(1) INWARD(2)
#undef INWARD
#define STORE(c) \
		to[c * 4] = left + in_u##c; to[c * 4 + 1] = top + in_v##c; \
		to[c * 4 + 2] = right - in_u##c; to[c * 4 + 3] = bottom - in_v##c;
		STORE(0) STORE(1) STORE(2)
#undef STORE
	}
	/* a line: any */
	for (int i = count - count % 3; i < count; i++, to += 4)
	{
		to[0] = -1024; to[1] = -1024; to[2] = 1024; to[3] = 1024;
	}
	s_stats.bounds_ns += nanoseconds() - from;
	vkCmdBindVertexBuffers(cmd(), 1, 1, &v.bounds.buffer, &at);
}

static void draw_vertices(Target *t, unsigned key, VkDescriptorSet set, const VkRect2D *clip, const Push *push, const GpuVertex *vertices, int count)
{
	const unsigned base = room(&v.vertex_cursor, count * sizeof(GpuVertex), 64, VERTEX_BYTES);

	memcpy(v.vertices.map + base, vertices, count * sizeof(GpuVertex));
	begin_pass(t, 0);
	if (!v.clip_valid)
	{
		const VkViewport viewport = { 0, 0, t->w, t->h, 0, 1 };

		vkCmdSetViewport(cmd(), 0, 1, &viewport);
	}
	if (!v.clip_valid || memcmp(&v.clip, clip, sizeof(*clip)))
		vkCmdSetScissor(cmd(), 0, 1, clip);
	v.clip = *clip; v.clip_valid = 1;
	bind(pipeline(key), set, base);
	if (HAS_BOUNDS(key >> 12 & 127))
		bind_bounds(vertices, count);
	set_push(push);
	vkCmdDraw(cmd(), count, 1, 0, 0);
	s_stats.draws++; s_stats.triangles += count / 3;
}

/* Marks the pixels that pass in the frame's alpha, after taking off what marks were there. The game
 * draws them black and added, so they have no colour. */
static void draw_marks(Target *t, const VkRect2D *clip, const Push *push, const GpuState *s, const GpuVertex *vertices, int count)
{
	const VkDescriptorSet set = image_set(&v.black, 0, 0);
	const int frame = t == &v.frames[1];
	float x0 = t->w, y0 = t->h, x1 = 0, y1 = 0;
	int area[4];

	for (int i = 0; i < count; i++)
	{
		x0 = vertices[i].x < x0 ? vertices[i].x : x0; x1 = vertices[i].x > x1 ? vertices[i].x : x1;
		y0 = vertices[i].y < y0 ? vertices[i].y : y0; y1 = vertices[i].y > y1 ? vertices[i].y : y1;
	}
	area[0] = (int)x0 - 1; area[1] = (int)y0 - 1; area[2] = (int)x1 + 2 - area[0]; area[3] = (int)y1 + 2 - area[1];

	const VkRect2D r = clip_rect(t, area);
	if (!r.extent.width || !r.extent.height || r.extent.width > GPU_COUNT_SIZE || r.extent.height > GPU_COUNT_SIZE || s->flipped)
		return;
	if (!v.marked)
	{
		GpuVertex wipe[6];

		memset(wipe, 0, sizeof(wipe));
		for (int i = 0; i < 6; i++)
		{
			wipe[i].x = i == 1 || i == 2 || i == 4 ? t->w : -1; wipe[i].y = i == 2 || i > 3 ? t->h : -1; wipe[i].rhw = 1;
		}
		/* the triangles 0 1 2 and 3 4 5: top left, top right, bottom right; top left, bottom right, bottom left */
		draw_vertices(t, pipeline_key(t->kind, SHADER_MARK, 0, 0, 0, 0, 0, VK_COMPARE_OP_ALWAYS), set, &r, push, wipe, 6);
		v.marked = 1; v.mark_frame = frame;
		v.mark_rect[0] = r.offset.x; v.mark_rect[1] = r.offset.y; v.mark_rect[2] = r.extent.width; v.mark_rect[3] = r.extent.height;
	}
	draw_vertices(t, pipeline_key(t->kind, SHADER_MARK, 1, s->cull, 0, s->depth_test, 0, s->depth_func), set, clip, push, vertices, count);
}

#ifdef HOST_VK
static void watch_texture(int texture);
#endif

/* The game's text, bars and frames are at one depth, with edges a hundredth of a pixel past the pixels'
 * middles: with several samples they would be half a pixel of a blend. The rectangles go out to the edges
 * of the pixels they drew with one sample, and their texture with them. */
#define HUD_RHW (1 / 64.0f)

static float snap(float at) { return ceilf(at - 0.01f) - 0.49f; }

/* Half a rectangle: a corner and its two neighbours, along x and along y */
static void snap_half(GpuVertex *q)
{
	for (int i = 0; i < 3; i++)
	{
		GpuVertex *c = &q[i], *a = &q[(i + 1) % 3], *b = &q[(i + 2) % 3];

		if (a->y != c->y)
		{
			GpuVertex *other = a;

			a = b; b = other;
		}
		if (a->y != c->y || b->x != c->x || a->x == c->x || b->y == c->y)
			continue;

		const float x0 = snap(c->x), x1 = snap(a->x), y0 = snap(c->y), y1 = snap(b->y);
		const float ux = (a->u - c->u) / (a->x - c->x), vx = (a->v - c->v) / (a->x - c->x);
		const float uy = (b->u - c->u) / (b->y - c->y), vy = (b->v - c->v) / (b->y - c->y);
		const float cx = x0 - c->x, ax = x1 - a->x, cy = y0 - c->y, by = y1 - b->y;

		c->u += cx * ux + cy * uy; c->v += cx * vx + cy * vy;
		a->u += ax * ux + cy * uy; a->v += ax * vx + cy * vy;
		b->u += cx * ux + by * uy; b->v += cx * vx + by * vy;
		c->x = b->x = x0; a->x = x1;
		c->y = a->y = y0; b->y = y1;
		return;
	}
}

static const GpuVertex *snap_rectangles(const GpuVertex *vertices, int count)
{
	static GpuVertex snapped[GPU_MAX_BATCH + 6];

	if (count > GPU_MAX_BATCH + 6)
		return vertices;
	memcpy(snapped, vertices, count * sizeof(GpuVertex));
	for (GpuVertex *q = snapped; q + 3 <= snapped + count; q += 3)
		if (q[0].rhw == HUD_RHW && q[1].rhw == HUD_RHW && q[2].rhw == HUD_RHW)
			snap_half(q);
	return snapped;
}

void gpu_draw(int frame, const GpuState *s, const GpuVertex *vertices, int count)
{
	Target *t = &v.frames[frame];
	Target *texture = s->texture > 0 && s->texture < v.texture_top && v.textures[s->texture].image ? &v.textures[s->texture] : &v.black;
	const VkRect2D clip = clip_rect(t, s->clip);
	int blend = s->blend;
	const int lamps = s->lit && v.lamp_count, shader = (t->kind == PASS_SAMPLED && s->mode != GPU_DIFFUSE) * 48 + s->mode * 16 + (s->alpha_ref < GPU_ALPHA_REF_OFF) +
		(s->fog_scale != 0) * 2 + lamps * 4 + (s->fade_range > 0) * 8;
	Push push = { { 2.0f / t->w, 2.0f / t->h, s->flipped ? -1.0f : 1.0f, 0 },
		{ s->fog_colour[0], s->fog_colour[1], s->fog_colour[2], s->fog_scale } };

	if (count <= 0 || !clip.extent.width || !clip.extent.height)
		return;
	if (s->fade_range > 0)
	{
		push.fade[0] = s->fade_scale; push.fade[1] = s->fade_start;
		push.fade[2] = 1 / s->fade_range; push.fade[3] = blend != GPU_BLEND_OFF && blend != GPU_BLEND_ALPHA;
	}
	/* over what is behind it, the sky first of all: the fade, and the edges of what is cut out */
	if (blend == GPU_BLEND_OFF && (s->fade_range > 0 || s->alpha_ref < GPU_ALPHA_REF_OFF))
	{
		push.solid = 1; blend = GPU_BLEND_ALPHA;
	}
	push.alpha_ref = s->alpha_ref < GPU_ALPHA_REF_OFF ? s->alpha_ref : 0;
	push.lamps = lamps ? v.lamp_count : 0;

	make_room((count + 12) * sizeof(GpuVertex) + 192);
	if (s->count)
	{
		draw_marks(t, &clip, &push, s, vertices, count);
		return;
	}
#ifdef HOST_VK
	watch_texture(s->texture);
#endif
	/* A texture just made and never loaded */
	if (texture->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
		texture = &v.black;
	texture->drawn = v.recordings;
	if (t->kind == PASS_SAMPLED && !s->lines && (vertices[0].rhw == HUD_RHW || vertices[count - 1].rhw == HUD_RHW))
		vertices = snap_rectangles(vertices, count);

	if (v.fog_new || v.lamps_new || !v.constants_valid)
	{
		if (v.fog_new)
		{
			v.fog_offset = room(&v.constant_cursor, sizeof(v.fog), 256, CONSTANT_BYTES);
			memcpy(v.constant_buffer.map + v.fog_offset, v.fog, sizeof(v.fog));
		}
		if (v.lamps_new)
		{
			v.lamp_offset = room(&v.constant_cursor, sizeof(v.lamps), 256, CONSTANT_BYTES);
			memcpy(v.constant_buffer.map + v.lamp_offset, v.lamps, sizeof(v.lamps));
		}
		v.fog_new = v.lamps_new = 0; v.constants_valid = 1;
		const uint32_t offsets[2] = { v.fog_offset, v.lamp_offset };
		vkCmdBindDescriptorSets(cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, v.layout, 1, 1, &v.constants, 2, offsets);
	}
	draw_vertices(t, pipeline_key(t->kind, shader, blend, s->cull, s->lines != 0, s->depth_test != 0, s->depth_write != 0, s->depth_func & 7),
		image_set(texture, s->smooth & 3, 0), &clip, &push, vertices, count);
}

int gpu_counted(void) { return v.counted; }

#ifdef HOST_VK
/* HOST_WATCH: what each frame took */
static unsigned s_frame_of[GPU_MAX_TEXTURES], s_frame_number = 1, s_frame_textures;

static void watch_texture(int texture)
{
	if (texture > 0 && texture < GPU_MAX_TEXTURES && s_frame_of[texture] != s_frame_number)
	{
		s_frame_of[texture] = s_frame_number;
		s_frame_textures++;
	}
}

static void watch_present(void)
{
	static unsigned draws, triangles, textures, passes;

	/* the statistics start again every 5 seconds */
	if (getenv("HOST_WATCH") && s_stats.draws > draws)
		printf("[frame] %u: %u draws, %u triangles, %u textures used, %u sent, %u passes\n", s_frame_number, s_stats.draws - draws,
			s_stats.triangles - triangles, s_frame_textures, s_stats.textures >= textures ? s_stats.textures - textures : 0,
			s_stats.passes >= passes ? s_stats.passes - passes : 0);
	draws = s_stats.draws; triangles = s_stats.triangles; textures = s_stats.textures; passes = s_stats.passes;
	s_frame_number++; s_frame_textures = 0;
}
#endif

/* ----------------------------------------------------------------- display */

static void log_stats(void)
{
	static unsigned last;
	const unsigned now = microseconds(), f = ++s_stats.frames;

	/* of the frame before last, by now */
	s_stats.gpu_us += s_stats.gpu_now;
	if (s_stats.gpu_now > s_stats.gpu_most)
		s_stats.gpu_most = s_stats.gpu_now;
	s_stats.gpu_now = 0;

	if (!last)
		last = now;
	if (now - last < 5000000)
		return;
	printf("[render] %u frames in %u ms; per frame: %u draws, %u triangles, %u passes, "
		"the GPU busy %u us, at most %u, %u us waiting for it, "
		"%u us for the display; %u pictures and %u textures sent, %u read backs, %u submits, %d textures, %d pipelines, "
		"%u us submitting per frame, at most %u, %u us making pipelines, %u us on texture bounds per frame\n", f, (now - last) / 1000,
		s_stats.draws / f, s_stats.triangles / f, s_stats.passes / f,
		s_stats.gpu_us / f, s_stats.gpu_most, s_stats.wait_us / f, s_stats.acquire_us / f,
		s_stats.uploads, s_stats.textures, s_stats.reads, s_stats.submits, v.texture_count, v.pipeline_count,
		s_stats.submit_us / f, s_stats.submit_most, s_stats.pipeline_us, (unsigned)(s_stats.bounds_ns / f / 1000));
	memset(&s_stats, 0, sizeof(s_stats));
	last = now;
}

#ifdef HOST_VK
static unsigned acquire(void) { static unsigned next; return next++ % v.swap_count; }
static void present(Target *t, unsigned index) { submit(); }

void gpu_read_screen(unsigned char *rgb)
{
	const unsigned char *p = v.screen_buffer.map;

	if (!v.shown)
		return;
	read_image(v.shown);
	for (int i = 0; i < GPU_SCREEN_W * GPU_SCREEN_H; i++, p += 4, rgb += 3)
	{
		rgb[0] = p[2]; rgb[1] = p[1]; rgb[2] = p[0];
	}
}
#else
static unsigned acquire(void)
{
	const unsigned from = microseconds();
	uint32_t index = 0;

	VK(vkAcquireNextImageKHR(v.device, v.swapchain, UINT64_MAX, VK_NULL_HANDLE, v.acquire_fence, &index));
	VK(vkWaitForFences(v.device, 1, &v.acquire_fence, VK_TRUE, UINT64_MAX));
	VK(vkResetFences(v.device, 1, &v.acquire_fence));
	s_stats.acquire_us += microseconds() - from;
	return index;
}

static void present(Target *t, unsigned index)
{
	uint32_t image = index;
	VkPresentInfoKHR info = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };

	set_layout(t, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
	submit();
	info.swapchainCount = 1; info.pSwapchains = &v.swapchain; info.pImageIndices = &image;
	VK(vkQueuePresentKHR(v.queue, &info));
}
#endif

void gpu_present(int frame)
{
	Target *from = &v.frames[frame];
	int w = GPU_SCREEN_W, h = GPU_SCREEN_H;
	unsigned index;

	if (!from->image)
		return;
	if (v.clear_colour[frame])
		begin_pass(from, 0);			/* only cleared */
	if (v.marked)
	{
		if (!v.back_wanted)				/* one at a time */
		{
			const int *r = v.mark_rect;

			draw_quad(&v.back, 0, 0, 0, r[2], r[3], &v.frames[v.mark_frame], r[0], r[1], r[2], r[3], 0);
			v.back_wanted = 2; v.back_area = r[3] << 8 | r[2];
		}
		v.marked = 0;
	}
	/* Scaled to fit, keeping its shape */
	if (GPU_SCREEN_W * from->h > GPU_SCREEN_H * from->w)
		w = GPU_SCREEN_H * from->w / from->h;
	else
		h = GPU_SCREEN_W * from->h / from->w;
	index = acquire();
	draw_quad(&v.swap[index], 1, (GPU_SCREEN_W - w) / 2, (GPU_SCREEN_H - h) / 2, w, h, from, 0, 0, from->w, from->h,
		w == (int)from->w && h == (int)from->h ? 0 : 3);
	v.shown = &v.swap[index];
	present(v.shown, index);
#ifdef HOST_VK
	watch_present();
#endif
	log_stats();
}

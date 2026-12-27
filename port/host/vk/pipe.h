/* gpu.h's calls through a pipe: a word that says which, its numbers as words, then its data, all in
 * the byte order of the game's build. server.c swaps what is a number and leaves what is bytes. */
enum
{
	PIPE_OPEN = 1, PIPE_CLOSE, PIPE_CREATE, PIPE_DESTROY, PIPE_LOAD, PIPE_FOG, PIPE_LAMPS, PIPE_DRAW,
	PIPE_CLEAR, PIPE_READ, PIPE_WRITE, PIPE_PICTURE, PIPE_COUNTED, PIPE_PRESENT, PIPE_SCREEN, PIPE_LEVELS
};

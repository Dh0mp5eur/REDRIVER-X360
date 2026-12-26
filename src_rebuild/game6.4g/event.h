/*
 * event.h - globals and functions of event.c used by other files
 */

#ifndef EVENT_H
#define EVENT_H

#include "dr_types.h"

// NOTE: [A] a float of the compiled commands: it follows shorts, at any even address, where the Xbox
// 360's processor can't read or write a float
#ifdef _MSC_VER
typedef float PACKED_FLOAT;
#else
typedef float PACKED_FLOAT __attribute__((aligned(1)));
#endif

// EVENT fields the script compiler reuses for the trigger
#define EVENT_TRIGGER_CELL(ev)	(*(int *)&(ev)->position.vy)	// TRIGGER_CELL: cell number
#define EVENT_RADIUS_SQR(ev)	((ev)->position.vz)				// TRIGGER_RADIUS: radius squared
#define EVENT_TRIGGER_X(ev)		((ev)->position.vw)				// TRIGGER_RADIUS: x
#define EVENT_TRIGGER_Z(ev)		(*(float *)&(ev)->node)			// TRIGGER_RADIUS: z
#define EVENT_PARENT_ID(ev)		(*(short *)&(ev)->position.vx)	// MULTIEVENT: id of the first event

// globals
extern MODEL *event_model_list[512];
extern EVENT *FirstEvent;
extern int num_event_models;

// functions
extern void DestroyEvents(void);
extern void DisplayEvents(void);
extern void DrawMoveableObjects(void);
extern void EventHandler(void);
extern void InitEventGlobals(void);
extern void KillEvent(int id);
extern void ResetBoxes(void);
extern void TriggerEvent(short id);

#endif // EVENT_H

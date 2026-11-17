#ifndef CORE_PLUGIN_H
#define CORE_PLUGIN_H

#include "core/scene.h"
#include "draw/framebuffer.h"

// How behaviour is added to the visualizer without the core knowing what was
// added. A plugin fills in a descriptor and hands it over; the core keeps a
// chain of descriptors and calls them in order. Nothing in core/ includes a
// plugin's header, and a plugin's state type is its own business -- the core
// only ever holds a void * it was given back.

// What a plugin is told about the frame it is working on.
typedef struct {
    FrameParams params;          // time, audio, wireframe
    const Framebuffer *previous; // last frame, for anything that feeds back
} FrameContext;

typedef struct {
    const char *name;
    // Builds whatever state this plugin needs for a frame of this size, or
    // returns NULL if it cannot (out of memory). A plugin that needs no
    // state may leave this NULL.
    void *(*Create)(int width, int height);
    void (*Render)(void *state, Framebuffer *fb, const FrameContext *frame);
    // Frees what Create returned. May be NULL when Create was.
    void (*Destroy)(void *state);
} Plugin;

// A chain owns one state per plugin and runs them in the order given.
typedef struct PluginChain PluginChain;

// Creates the state for every plugin in the list. If any Create fails, the
// ones already built are destroyed and this returns NULL: a half-built chain
// is never handed back. The descriptors must outlive the chain (they are
// normally static). A count of zero is allowed and gives a chain that does
// nothing, so a caller with no plugins needs no special case.
PluginChain *PluginChain_Create(const Plugin *const *plugins, int count,
                                int width, int height);

// Runs every plugin in order, each one seeing what the previous wrote.
void PluginChain_Render(PluginChain *chain, Framebuffer *fb,
                        const FrameContext *frame);

void PluginChain_Destroy(PluginChain *chain);

#endif

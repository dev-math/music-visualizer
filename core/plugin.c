#include "core/plugin.h"
#include <assert.h>
#include <stdlib.h>

struct PluginChain {
    const Plugin *const *plugins;
    void **states;
    int count;
};

// Destroys the first `built` states, which is both how a chain is torn down
// and how a failed Create unwinds what it already made.
static void destroy_states(PluginChain *chain, int built) {
    for (int i = 0; i < built; i++) {
        const Plugin *plugin = chain->plugins[i];
        if (plugin->Destroy != NULL && chain->states[i] != NULL)
            plugin->Destroy(chain->states[i]);
    }
}

PluginChain *PluginChain_Create(const Plugin *const *plugins, int count,
                                int width, int height) {
    // An empty chain is a legitimate request (no effects at all), and then
    // there is no array to point at.
    assert(count >= 0 && (count == 0 || plugins != NULL));

    PluginChain *chain = malloc(sizeof *chain);
    if (chain == NULL)
        return NULL;
    *chain = (PluginChain){plugins, NULL, count};

    chain->states = calloc((size_t)count + 1, sizeof *chain->states);
    if (chain->states == NULL) {
        free(chain);
        return NULL;
    }

    for (int i = 0; i < count; i++) {
        if (plugins[i]->Create == NULL)
            continue;
        chain->states[i] = plugins[i]->Create(width, height);
        if (chain->states[i] == NULL) {
            destroy_states(chain, i);
            free(chain->states);
            free(chain);
            return NULL;
        }
    }

    return chain;
}

void PluginChain_Render(PluginChain *chain, Framebuffer *fb,
                        const FrameContext *frame) {
    assert(chain != NULL && fb != NULL && frame != NULL);
    for (int i = 0; i < chain->count; i++)
        chain->plugins[i]->Render(chain->states[i], fb, frame);
}

void PluginChain_Destroy(PluginChain *chain) {
    if (chain == NULL)
        return;
    destroy_states(chain, chain->count);
    free(chain->states);
    free(chain);
}

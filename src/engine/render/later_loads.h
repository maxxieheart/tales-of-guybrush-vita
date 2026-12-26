// Models and pictures loaded while the game is played: what a place keeps hidden when it opens, and what the interface opens in play (the
// map, the close look at an item, the items' own pictures). Each of them was read, unpacked and handed to the graphics chip in the frame that
// first showed it - on the Vita ~20 ms a model or picture (play6), the map's 29 models 425 ms, a cut-scene's first picture 100 - 340 ms.
//
// The background thread (anim/read_ahead.h) reads and unpacks them, before the chores waiting there; the drawing takes over a few
// milliseconds' worth a frame (Renderer::load_later). What is wanted before its turn is loaded then and there, as before.
// TOMI_LOAD_WHEN_SHOWN=1, or load-when-shown.txt in the data folder: nothing ahead of what is shown, as before.
#pragma once

#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "render/mesh.h"
#include "render/texture.h"

namespace tt {

class ResourceSystem;

class LaterLoads {
public:
    // `ready`: what the drawing wants done to every model it gets (any thread)
    LaterLoads(ResourceSystem &res, bool keep_pvrtc, void (*ready)(MeshData &));
    ~LaterLoads();
    LaterLoads(const LaterLoads &) = delete;
    LaterLoads &operator=(const LaterLoads &) = delete;

    struct Loaded {
        std::string name;                        // lower case
        bool kept = false;                       // asked for to stay (below)
        std::unique_ptr<MeshData> model;         // one of the two
        std::unique_ptr<TextureImage> picture;
        size_t bytes = 0;
    };
    // The drawing thread's. A name asked for already is not read again. `kept`: for the whole run, read after everything else
    void ask(const std::string &name, bool model, bool kept);
    bool take(Loaded &out);   // the next one that has been read, if any
    // a location change: what the last place asked for goes (what is kept stays asked for)
    void drop();
    // something asked for has not been taken yet
    bool waiting() const;
    // The models and pictures (lower case) that the agents of these scene files name, and of the scenes they refer to: worked out on the
    // background thread, without opening them. named(): true once they are there
    void look_at(std::vector<std::string> scenes);
    bool named(std::set<std::string> &models, std::set<std::string> &pictures);

private:
    struct Shared;
    std::shared_ptr<Shared> s_;   // (the background thread's jobs hold it too)
};

}  // namespace tt

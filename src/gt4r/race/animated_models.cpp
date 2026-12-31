#include "gt4r/race/animated_models.h"

#include "base/log.h"
#include "gt4r/formats/model/mdls.h"
#include "render/deferred_uploads.h"
#include "render/gpu_model.h"

#include <SDL3/SDL_cpuinfo.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <future>
#include <map>
#include <set>
#include <system_error>
#include <thread>
#include <unordered_map>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace gt4r::race {

namespace {

namespace scene = gt3r::scene;

// What a model's draw program reads of the registers: its key-shape switches and morph weights, and the moves of the
// whole model before its shapes; `other`: it reads them in any other way (not handled here).
struct ProgramUse {
    int switch_cell = -1, weight_cell = -1, cases = 0;
    int switch2_cell = -1, cases2 = 0; // a second switch on another register (Ice Arena's people)
    std::vector<AnimatedModels::Layer> layers; // each switch with the weight set before it (a sky's aeroplanes and their trails)
    bool other = false;
    std::set<u32> texture_sets;
    bool calls = false; // it draws other models by their numbers
    std::vector<AnimatedModels::Move> moves; // matrix commands by register, before any shape is drawn
    bool drawn = false;                     // a shape was drawn on some path
    std::array<float, 16> pivot{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; // the matrix at the first move
};

using Mat = std::array<float, 16>;
constexpr Mat kId{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
Mat mul(const Mat& a, const Mat& b) {
    Mat r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k) r[size_t(i * 4 + j)] += a[size_t(i * 4 + k)] * b[size_t(k * 4 + j)];
    return r;
}
// The row-vector turn by an angle about an axis (as the shared engine's GTM1 reader turns).
Mat rotation(float ax, float ay, float az, float radians) {
    const float len = std::sqrt(ax * ax + ay * ay + az * az);
    if (!(len > 0)) return kId;
    ax /= len, ay /= len, az /= len;
    const float c = std::cos(radians), s = std::sin(radians), t = 1 - c;
    return Mat{t * ax * ax + c, t * ax * ay + s * az, t * ax * az - s * ay, 0, t * ax * ay - s * az, t * ay * ay + c, t * ay * az + s * ax, 0,
               t * ax * az + s * ay, t * ay * az - s * ax, t * az * az + c, 0, 0, 0, 0, 1};
}
// The inverse of a matrix of turns, scales and a translation (row vectors).
Mat inverse_affine(const Mat& m) {
    const float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (std::fabs(det) < 1e-12f) return kId;
    Mat r = kId;
    r[0] = (e * i - f * h) / det, r[1] = (c * h - b * i) / det, r[2] = (b * f - c * e) / det;
    r[4] = (f * g - d * i) / det, r[5] = (a * i - c * g) / det, r[6] = (c * d - a * f) / det;
    r[8] = (d * h - e * g) / det, r[9] = (b * g - a * h) / det, r[10] = (a * e - b * d) / det;
    for (int j = 0; j < 3; ++j) r[size_t(12 + j)] = -(m[12] * r[size_t(j)] + m[13] * r[size_t(4 + j)] + m[14] * r[size_t(8 + j)]);
    return r;
}

// Walks a draw program from its start over every path. (The commands' sizes are the converter's:
// docs/formats/model.md "Draw programs".)
ProgramUse scan_program(ByteSpan b, size_t start) {
    ProgramUse use;
    std::set<size_t> seen;
    std::vector<size_t> work{start};
    int weight = -1; // the last weight's register, on the first path walked
    bool several = false, third = false;
    std::vector<Mat> stack{kId}; // the literal matrix commands' stack, on the first path walked
    auto s16_at = [&](size_t o) { return s32(s16(rd16(b, o))); };
    while (!work.empty()) {
        size_t pc = work.back();
        work.pop_back();
        while (pc < b.size() && seen.insert(pc).second) {
            const u8 op = b[pc];
            const size_t a = pc + 1;
            if (op == 0x00) break;
            if (op == 0x06 || op == 0x4D) {
                if (a + 3 > b.size()) return use;
                const u32 n = b[a + 2];
                const size_t tab = a + 3;
                if (tab + 2 * size_t(n) > b.size()) return use;
                for (u32 k = 0; k < n; ++k) work.push_back(size_t(s64(tab + 2 * k) + s16_at(tab + 2 * k)));
                if (op == 0x4D) {
                    const int cell = int(rd16(b, a));
                    bool known = false;
                    for (const AnimatedModels::Layer& l : use.layers) known |= l.switch_cell == cell;
                    if (!known) use.layers.push_back({weight, cell, int(n)});
                    if (use.switch_cell < 0) use.switch_cell = cell, use.cases = int(n);
                    else if (use.switch_cell != cell) {
                        // A second switch on its own register; a third is not handled.
                        if (use.switch2_cell < 0) use.switch2_cell = cell, use.cases2 = int(n);
                        else if (use.switch2_cell != cell) third = true;
                    }
                }
                pc = tab + 2 * size_t(n);
                continue;
            }
            if (op == 0x07) {
                if (a + 17 > b.size()) return use;
                const u32 n = b[a + 16];
                for (u32 k = 0; k < n && a + 19 + 2 * k <= b.size(); ++k) work.push_back(size_t(s64(a + 17 + 2 * k) + s16_at(a + 17 + 2 * k)));
                if (n) break;
                pc = a + 17;
                continue;
            }
            if (op == 0x08) {
                if (a + 1 > b.size()) return use;
                pc = size_t(s64(a) + std::int8_t(b[a]));
                continue;
            }
            if (op == 0x09) {
                if (a + 2 > b.size()) return use;
                pc = size_t(s64(a) + s16_at(a));
                continue;
            }
            if (op == 0x0A) {
                if (a + 1 > b.size()) return use;
                const size_t skip = a + 1 + 12 * size_t(b[a]);
                if (skip + 2 > b.size()) return use;
                work.push_back(size_t(s64(skip) + s16_at(skip)));
                pc = skip + 2;
                continue;
            }
            const int n = mdls::command_operand_bytes(op);
            if (n < 0 || a + size_t(n) > b.size()) {
                use.other = true;
                return use;
            }
            if (op == 0x4C) {
                if (use.weight_cell < 0) use.weight_cell = int(rd16(b, a));
                else if (use.weight_cell != int(rd16(b, a))) several = true;
                weight = int(rd16(b, a));
            }
            if (op >= 0x02 && op <= 0x05) use.drawn = true;
            use.calls |= op == 0x02 || op == 0x03;
            if (use.moves.empty() && !use.drawn) { // the matrix the model's moves are made in
                auto f = [&](size_t o) {
                    float v;
                    std::memcpy(&v, b.data() + o, 4);
                    return v;
                };
                Mat& top = stack.back();
                if (op == 0x0C) stack.push_back(top);
                else if (op == 0x0D && stack.size() > 1) stack.pop_back();
                else if (op == 0x0F || op == 0x10) {
                    Mat m;
                    for (int k = 0; k < 16; ++k) m[size_t(k)] = f(a + 4 * size_t(k));
                    top = op == 0x0F ? m : mul(m, top);
                } else if (op == 0x11) {
                    for (int j = 0; j < 4; ++j) top[size_t(12 + j)] += f(a) * top[size_t(j)] + f(a + 4) * top[size_t(4 + j)] + f(a + 8) * top[size_t(8 + j)];
                } else if (op == 0x12) {
                    for (int r = 0; r < 3; ++r)
                        for (int j = 0; j < 4; ++j) top[size_t(r * 4 + j)] *= f(a + 4 * size_t(r));
                } else if (op == 0x13) {
                    top = mul(rotation(f(a), f(a + 4), f(a + 8), f(a + 12)), top);
                } else if (op >= 0x14 && op <= 0x16) {
                    top = mul(rotation(op == 0x14, op == 0x15, op == 0x16, f(a) * 3.14159265f / 180.0f), top);
                }
            }
            if (op >= 0x44 && op <= 0x4B && op != 0x47) {
                // A move of the whole model (before its shapes, once on every path) is taken; any other is not.
                AnimatedModels::Move m{op, int(rd16(b, a))};
                bool known = false;
                for (const AnimatedModels::Move& have : use.moves) known |= have.op == m.op && have.cell == m.cell;
                if (use.drawn) use.other = true;
                else if (!known) {
                    if (use.moves.empty()) use.pivot = stack.back();
                    use.moves.push_back(m);
                }
            }
            if (op == 0x54 || op == 0x55) use.other = true;
            if (op == 0x2B) use.texture_sets.insert(b[a]);
            if (op == 0x2C) use.texture_sets.insert(rd16(b, a));
            pc = a + size_t(n);
        }
    }
    // Several weights: each switch with its own. Else one weight, and no more than two switches.
    std::set<int> weights;
    for (const AnimatedModels::Layer& l : use.layers) weights.insert(l.weight_cell);
    const bool layered = several && use.moves.empty() && weights.size() == use.layers.size() && !weights.count(-1);
    if (!layered) use.layers.clear(), use.other |= several || third;
    return use;
}

float as_f(u32 v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

} // namespace

AnimatedModels::AnimatedModels(ByteSpan set, float color_scale, const gt3r::gtm1::Options& decode, const std::atomic<bool>* beside) {
    if (!mdls::is_mdls(set)) return;
    const mdls::Header h = mdls::read_header(set);
    script_ = mdls::Script::parse(set);
    if (script_.empty()) return;
    state_ = mdls::ScriptState(script_);
    time_cell_ = script_.host_cell("time"), step_cell_ = script_.host_cell("deltaT");

    std::set<u32> used_sets, calling;
    int most_cases = 1;
    bool any_weight = false;
    for (u32 i = 0; i < h.models && i < script_.models.size(); ++i) {
        if (script_.models[i].draw < 0 && script_.models[i].tick < 0) continue;
        const u32 program = rd32(set, h.model_table + 0x28 * size_t(i) + 0x18);
        if (!program || program >= h.size) continue;
        const ProgramUse use = scan_program(set.first(h.size), program);
        if (use.other || (use.switch_cell < 0 && use.weight_cell < 0 && use.moves.empty())) continue;
        Animated a;
        a.layers = use.layers;
        if (use.switch2_cell >= 0 && use.layers.empty() && use.cases * use.cases2 > 256) continue;
        a.model = i, a.switch_cell = use.switch_cell, a.weight_cell = use.weight_cell, a.moves = use.moves;
        if (use.switch2_cell >= 0 && a.layers.empty()) a.switch2_cell = use.switch2_cell, a.cases2 = std::max(use.cases2, 1);
        a.pivot = use.pivot, a.pivot_inverse = inverse_affine(use.pivot);
        a.keys.resize(size_t(use.switch_cell >= 0 && a.layers.empty() ? std::max(use.cases, 1) : 1) * size_t(a.cases2));
        if (a.switch2_cell < 0) most_cases = std::max(most_cases, int(a.keys.size()));
        any_weight |= use.weight_cell >= 0 && a.layers.empty();
        used_sets.insert(use.texture_sets.begin(), use.texture_sets.end());
        if (use.calls) calling.insert(i);
        models_.push_back(std::move(a));
    }
    if (models_.empty()) return;

    // A copy of the set that lists only the texture sets those models use: decoding it reads
    // those pictures alone.
    Bytes trimmed(set.begin(), set.begin() + h.size);
    for (u32 l = 0; l < h.texture_lists; ++l) {
        const u32 list = rd32(set, h.texture_table + 4 * size_t(l));
        for (u32 t = 0; t < h.texture_sets && list && list + 4 * size_t(t) + 4 <= h.size; ++t)
            if (!used_sets.count(t)) std::memset(trimmed.data() + list + 4 * size_t(t), 0, 4);
    }
    size_t meshes = 0;
    // A decode of one model: what its switches and weights read, and where its shapes go. Models whose decodes ask the
    // registers for nothing that disagrees are decoded together: one conversion of the set and one reading of its
    // pictures for all of them.
    struct Decode {
        const Animated* model = nullptr;
        int end = 0; // the end of the blend: every weight without one of its own
        std::vector<std::pair<u32, u32>> registers;
        std::vector<std::pair<u16, float>> weights;
        scene::Mesh* out = nullptr;
    };
    struct Batch {
        bool alone = false; // (a program that calls other models' needs them)
        int end = 0;
        std::set<u32> models;
        std::map<u32, u32> registers;
        std::map<u16, float> weights;
        std::vector<Decode> decodes;
    };
    std::vector<Batch> batches;
    const auto add = [&](Decode d) {
        const bool alone = calling.count(d.model->model) != 0;
        auto takes = [&](const Batch& b) {
            if (b.alone || b.end != d.end || b.models.count(d.model->model) || b.weights.empty() != d.weights.empty()) return false;
            for (const auto& [cell, value] : d.registers)
                if (const auto it = b.registers.find(cell); it != b.registers.end() && it->second != value) return false;
            for (const auto& [cell, value] : d.weights)
                if (const auto it = b.weights.find(cell); it != b.weights.end() && it->second != value) return false;
            return true;
        };
        auto it = alone ? batches.end() : std::find_if(batches.begin(), batches.end(), takes);
        if (it == batches.end()) it = batches.insert(it, Batch{}), it->alone = alone, it->end = d.end;
        it->models.insert(d.model->model);
        it->registers.insert(d.registers.begin(), d.registers.end());
        it->weights.insert(d.weights.begin(), d.weights.end());
        it->decodes.push_back(std::move(d));
    };
    const int ends = any_weight ? 2 : 1;
    // The models with one switch or none: a key per case, both ends of the blend (the models with two switches: a key per
    // pair of cases).
    for (int end = 0; end < ends; ++end)
        for (int k = 0; k < most_cases; ++k)
            for (Animated& a : models_) {
                if (!a.layers.empty() || a.switch2_cell >= 0 || size_t(k) >= a.keys.size()) continue;
                Decode d;
                d.model = &a, d.end = end, d.out = end ? &a.keys[size_t(k)].second : &a.keys[size_t(k)].first;
                if (a.switch_cell >= 0) d.registers.push_back({u32(a.switch_cell), u32(k)});
                add(std::move(d));
            }
    for (Animated& a : models_) {
        if (!a.layers.empty() || a.switch2_cell < 0) continue;
        for (size_t key = 0; key < a.keys.size(); ++key)
            for (int end = 0; end < ends; ++end) {
                Decode d;
                d.model = &a, d.end = end, d.out = end ? &a.keys[key].second : &a.keys[key].first;
                d.registers = {{u32(a.switch_cell), u32(key / size_t(a.cases2))}, {u32(a.switch2_cell), u32(key % size_t(a.cases2))}};
                add(std::move(d));
            }
    }
    // The models in layers: the model with every switch at its first case, then each layer's cases at both ends.
    std::map<const Animated*, scene::Mesh> bases;
    for (Animated& a : models_) {
        if (a.layers.empty()) continue;
        const auto one = [&](size_t layer, int k, float end, scene::Mesh& out) {
            Decode d;
            d.model = &a, d.out = &out;
            for (size_t l = 0; l < a.layers.size(); ++l) {
                d.weights.push_back({u16(a.layers[l].weight_cell), l == layer ? end : 0.0f});
                if (a.layers[l].switch_cell >= 0) d.registers.push_back({u32(a.layers[l].switch_cell), l == layer ? u32(k) : 0u});
            }
            add(std::move(d));
        };
        one(a.layers.size(), 0, 0, bases[&a]);
        for (size_t l = 0; l < a.layers.size(); ++l) {
            a.layers[l].keys.resize(size_t(a.layers[l].cases));
            for (int k = 0; k < a.layers[l].cases; ++k) one(l, k, 0, a.layers[l].keys[size_t(k)].first), one(l, k, 1, a.layers[l].keys[size_t(k)].second);
        }
    }
    // A batch's shapes, in its own list of pictures; and which of its models add to what is behind them.
    struct Built {
        scene::Model model;
        std::set<u32> adds;
    };
    const auto build = [&](const Batch& b) {
        mdls::Scene sc;
        sc.color_scale = color_scale;
        sc.only_models.assign(b.models.begin(), b.models.end());
        sc.others_empty = !b.alone;
        sc.registers.assign(script_.register_cells, 0);
        for (const auto& [cell, value] : b.registers)
            if (cell < sc.registers.size()) sc.registers[cell] = value;
        sc.morph_weight = float(b.end);
        sc.morph_weights = b.weights;
        const Bytes block = mdls::to_gtm1(trimmed, nullptr, sc);
        const gt3r::gtm1::Gtm1 g = gt3r::gtm1::Gtm1::parse(block);
        gt3r::gtm1::Options o = decode;
        o.textures = true;
        if (b.alone) o.node = int(*b.models.begin());
        Built out;
        out.model = gt3r::gtm1::build_model(g, o, "animated");
        // A model drawn with ALPHA 0x48 (Cs x As + Cd) adds to what is behind it: the
        // spectators' camera flashes (a star on black). The shared engine's decode adds
        // so only for cars; here the blended passes of such a model are made additive.
        for (u32 model : b.models)
            for (const gt3r::gtm1::Draw& d : g.run(model))
                if (d.alpha_mode == 0x48) out.adds.insert(model);
        return out;
    };
    const auto store = [&](const Batch& b, Built built) {
        // Its pictures into the one list every pose draws with.
        std::vector<int> to(built.model.textures.size(), -1);
        std::map<int, scene::Mesh*> by_node;
        for (scene::Mesh& mesh : built.model.meshes) by_node.try_emplace(mesh.node, &mesh);
        for (const Decode& d : b.decodes) {
            const u32 model = d.model->model;
            scene::Mesh mesh;
            if (const auto it = by_node.find(int(model)); it != by_node.end()) mesh = std::move(*it->second);
            for (scene::Primitive& prim : mesh.primitives) {
                if (built.adds.count(model) && (prim.flags & scene::kAlphaBlend)) prim.flags = (prim.flags & ~u32(scene::kAlphaBlend)) | scene::kAdditive | scene::kNoDepthWrite;
                if (prim.texture < 0 || size_t(prim.texture) >= to.size()) continue;
                int& at = to[size_t(prim.texture)];
                if (at < 0) {
                    scene::Texture& t = built.model.textures[size_t(prim.texture)];
                    const auto same = [&t](const scene::Texture& have) {
                        return have.width == t.width && have.height == t.height && have.clamp_u == t.clamp_u && have.clamp_v == t.clamp_v &&
                               have.rgba == t.rgba;
                    };
                    const auto it = std::find_if(textures_.textures.begin(), textures_.textures.end(), same);
                    at = int(it - textures_.textures.begin());
                    if (it == textures_.textures.end()) textures_.textures.push_back(std::move(t));
                }
                prim.texture = at;
            }
            mesh.node = int(model);
            mesh.name = "node" + std::to_string(model);
            ++meshes;
            *d.out = std::move(mesh);
        }
    };
    try {
        // The batches on a few threads, stored in their order.
#ifdef __SWITCH__
        const size_t ahead = 2; // pin async decode workers across Switch Cores 1 & 2
#else
        const size_t ahead = std::clamp<size_t>(std::thread::hardware_concurrency() / 4, 1, 3);
#endif
        std::vector<std::future<Built>> made(batches.size());
        for (size_t i = 0; i < batches.size(); ++i) {
            const size_t window = ahead > (beside && *beside ? 1u : 0u) ? ahead - (beside && *beside ? 1u : 0u) : 0u;
            for (size_t k = i; k < batches.size() && k <= i + window; ++k)
                if (!made[k].valid())
                    made[k] = std::async(std::launch::async, [&build, &b = batches[k], k] {
#ifdef __SWITCH__
                        u64 core_mask = 0;
                        if (R_SUCCEEDED(svcGetInfo(&core_mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) {
                            const s32 target = s32(1 + (k & 1u));
                            if (core_mask & (1ull << target)) svcSetThreadCoreMask(CUR_THREAD_HANDLE, target, u32(core_mask & 0x7u));
                        }
#else
                        (void)k;
#endif
                        return build(b);
                    });
            store(batches[i], made[i].get());
        }
        for (Animated& a : models_) {
            if (a.layers.empty()) {
                if (ends == 1)
                    for (Key& key : a.keys) key.second = key.first;
                continue;
            }
            scene::Mesh& base = bases[&a];
            for (Layer& l : a.layers)
                for (Key& key : l.keys)
                    for (scene::Mesh* m : {&key.first, &key.second})
                        if (m->vertices.size() != base.vertices.size() || m->indices.size() != base.indices.size()) *m = base;
            a.keys[0].first = a.keys[0].second = std::move(base);
        }
    } catch (const std::exception& e) {
        LOG_WARN("Animated models: %s; they stay still", e.what());
        models_.clear();
        return;
    }
    // A key whose two ends do not line up (another count of vertices) is shown at its first end.
    for (Animated& a : models_)
        for (Key& key : a.keys)
            if (key.first.vertices.size() != key.second.vertices.size() || key.first.indices.size() != key.second.indices.size()) key.second = key.first;
    // Precompute sparse morph deltas and union bounding spheres once at load time.
    for (Animated& a : models_) {
        for (const Layer& l : a.layers) {
            for (const Key& lk : l.keys) {
                const auto& base = a.keys[0].first.vertices;
                for (const scene::Mesh* m : {&lk.first, &lk.second}) {
                    for (size_t v = 0; v < base.size() && v < m->vertices.size(); ++v)
                        if (((m->vertices[v].color ^ base[v].color) & 0xFF000000u) != 0) a.alpha_anim = true;
                }
            }
        }
        for (Key& key : a.keys) {
            const size_t nv = key.first.vertices.size();
            if (nv == 0) continue;
            float lo[3] = {key.first.vertices[0].pos[0], key.first.vertices[0].pos[1], key.first.vertices[0].pos[2]};
            float hi[3] = {lo[0], lo[1], lo[2]};
            auto grow = [&](const std::vector<scene::Vertex>& vs) {
                for (const scene::Vertex& v : vs)
                    for (int j = 0; j < 3; ++j) {
                        if (v.pos[j] < lo[j]) lo[j] = v.pos[j];
                        if (v.pos[j] > hi[j]) hi[j] = v.pos[j];
                    }
            };
            grow(key.first.vertices);
            if (a.layers.empty() && key.second.vertices.size() == nv) {
                grow(key.second.vertices);
                for (size_t v = 0; v < nv; ++v) {
                    const scene::Vertex &f = key.first.vertices[v], &t = key.second.vertices[v];
                    if (((f.color ^ t.color) & 0xFF000000u) != 0) a.alpha_anim = true;
                    const float dp0 = t.pos[0] - f.pos[0], dp1 = t.pos[1] - f.pos[1], dp2 = t.pos[2] - f.pos[2];
                    const float dn0 = t.normal[0] - f.normal[0], dn1 = t.normal[1] - f.normal[1], dn2 = t.normal[2] - f.normal[2];
                    const float du0 = t.uv[0] - f.uv[0], du1 = t.uv[1] - f.uv[1];
                    const bool hc = f.color != t.color;
                    if (dp0 == 0 && dp1 == 0 && dp2 == 0 && dn0 == 0 && dn1 == 0 && dn2 == 0 && du0 == 0 && du1 == 0 && !hc)
                        continue;
                    key.deltas.push_back({u32(v), {dp0, dp1, dp2}, {dn0, dn1, dn2}, {du0, du1}, hc});
                }
            }
            for (const Layer& l : a.layers)
                for (const Key& lk : l.keys) grow(lk.first.vertices), grow(lk.second.vertices);
            key.union_center[0] = 0.5f * (lo[0] + hi[0]);
            key.union_center[1] = 0.5f * (lo[1] + hi[1]);
            key.union_center[2] = 0.5f * (lo[2] + hi[2]);
            float r2 = 0;
            auto grow_r = [&](const std::vector<scene::Vertex>& vs) {
                for (const scene::Vertex& v : vs) {
                    const float dx = v.pos[0] - key.union_center[0], dy = v.pos[1] - key.union_center[1], dz = v.pos[2] - key.union_center[2];
                    const float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 > r2) r2 = d2;
                }
            };
            grow_r(key.first.vertices);
            if (a.layers.empty() && key.second.vertices.size() == nv) grow_r(key.second.vertices);
            for (const Layer& l : a.layers)
                for (const Key& lk : l.keys) grow_r(lk.first.vertices), grow_r(lk.second.vertices);
            key.union_radius = std::sqrt(r2);
            key.valid = true;
            key.has_deltas = !key.deltas.empty();
        }
    }
    analyze_scripts();
    // (Every script draws from one generator of random numbers, the main thread's.)
    if (!gt3r::render::DeferredUploads::current()) restart();
    LOG_INFO("Animated models: %zu of the set's, %d key shapes at most, %zu poses decoded", models_.size(), most_cases, meshes);
}

void AnimatedModels::analyze_scripts() {
    tick_meta_.assign(script_.models.size(), {});
    for (Animated& a : models_) a.draw_independent = false;
    if (script_.code.empty()) return;

    struct ScriptScan {
        bool ok = true;
        bool uses_cb = false;
        bool uses_rng = false;
        std::vector<u16> reads;
        std::vector<u16> writes;
    };
    const ByteSpan code(script_.code);
    std::vector<u8> visited(code.size(), 0);
    std::vector<size_t> work;
    auto scan = [&](s32 entry) -> ScriptScan {
        ScriptScan out;
        if (entry < 0 || size_t(entry) >= code.size()) {
            out.ok = false;
            return out;
        }
        std::fill(visited.begin(), visited.end(), u8(0));
        work.clear();
        work.push_back(size_t(entry));
        while (!work.empty()) {
            size_t pc = work.back();
            work.pop_back();
            while (pc < code.size() && !visited[pc]) {
                visited[pc] = 1;
                const u8 op = code[pc++];
                if ((op >= 0x30 && op <= 0x3C) || (op >= 0x80 && op <= 0x8C) ||
                    op == 0x21 || op == 0x28 || op == 0x40 || op == 0x41 || op == 0x42 ||
                    op == 0x44 || op == 0x45 || op == 0x46 ||
                    (op >= 0xA1 && op <= 0xA5) || (op >= 0xB0 && op <= 0xB2)) {
                    continue;
                }
                if (op == 0xA0) {
                    out.uses_rng = true;
                    continue;
                }
                switch (op) {
                case 0x10: case 0x13:
                    if (pc + 2 > code.size()) { out.ok = false; return out; }
                    pc += 2;
                    break;
                case 0x11:
                    if (pc + 4 > code.size()) { out.ok = false; return out; }
                    pc += 4;
                    break;
                case 0x12: case 0x14: {
                    if (pc + 2 > code.size()) { out.ok = false; return out; }
                    const u16 opnd = rd16(code, pc);
                    pc += 2;
                    if (op == 0x12) out.reads.push_back(opnd);
                    else out.writes.push_back(opnd);
                    break;
                }
                case 0x20:
                    if (pc + 1 > code.size()) { out.ok = false; return out; }
                    pc += 1;
                    break;
                case 0x22: {
                    if (pc + 3 > code.size()) { out.ok = false; return out; }
                    const size_t place = rd16(code, pc + 1);
                    pc += 3;
                    if (place >= code.size()) { out.ok = false; return out; }
                    work.push_back(place);
                    break;
                }
                case 0x23:
                    if (pc + 1 > code.size()) { out.ok = false; return out; }
                    ++pc;
                    goto next_path;
                case 0x24:
                    if (pc + 2 > code.size()) { out.ok = false; return out; }
                    pc = rd16(code, pc);
                    if (pc >= code.size()) { out.ok = false; return out; }
                    break;
                case 0x25: {
                    if (pc + 2 > code.size()) { out.ok = false; return out; }
                    const s32 rel = s16(rd16(code, pc));
                    pc += 2;
                    const s64 to = s64(pc) + rel;
                    if (to < 0 || size_t(to) >= code.size()) { out.ok = false; return out; }
                    pc = size_t(to);
                    break;
                }
                case 0x26: case 0x27: {
                    if (pc + 2 > code.size()) { out.ok = false; return out; }
                    const s32 rel = s16(rd16(code, pc));
                    pc += 2;
                    const s64 to = s64(pc) + rel;
                    if (to < 0 || size_t(to) >= code.size()) { out.ok = false; return out; }
                    work.push_back(size_t(to));
                    break;
                }
                case 0xC0: case 0xC1: {
                    if (pc + 4 > code.size()) { out.ok = false; return out; }
                    const u32 id = rd16(code, pc), opnd = rd16(code, pc + 2);
                    pc += 4;
                    out.uses_cb = true;
                    const u32 cnt = id == 2 ? 6u : 3u;
                    for (u32 k = 0; k < cnt; ++k) out.reads.push_back(u16(opnd + k));
                    break;
                }
                default:
                    out.ok = false;
                    return out;
                }
            }
        next_path:;
        }
        return out;
    };

    // Map each global cell operand -> sole reader model index (or -2 if multiple models read it).
    std::unordered_map<u16, int> reader_owner;
    auto mark_read = [&](u16 opnd, int owner) {
        auto [it, ins] = reader_owner.emplace(opnd, owner);
        if (!ins && it->second != owner) it->second = -2;
    };
    std::vector<ScriptScan> tick_scans(script_.models.size());
    std::vector<ScriptScan> draw_scans(script_.models.size());
    for (size_t m = 0; m < script_.models.size(); ++m) {
        const mdls::Script::Entries& e = script_.models[m];
        if (e.tick >= 0) {
            tick_scans[m] = scan(e.tick);
            for (u16 r : tick_scans[m].reads) mark_read(r, int(m));
        }
        if (e.draw >= 0) {
            draw_scans[m] = scan(e.draw);
            for (u16 r : draw_scans[m].reads) mark_read(r, int(m));
        }
    }
    for (const Animated& a : models_) {
        const int owner = int(a.model);
        auto mark_reg = [&](int cell) {
            if (cell >= 0 && cell < 0x4000) mark_read(u16(cell), owner);
        };
        mark_reg(a.switch_cell);
        mark_reg(a.switch2_cell);
        mark_reg(a.weight_cell);
        for (const Layer& l : a.layers) mark_reg(l.switch_cell), mark_reg(l.weight_cell);
        for (const Move& mv : a.moves) {
            const int cnt = mv.op == 0x44 ? 16 : (mv.op == 0x45 || mv.op == 0x46) ? 3 : mv.op == 0x48 ? 4 : 1;
            for (int k = 0; k < cnt; ++k) mark_reg(mv.cell + k);
        }
    }

    auto writes_self_only = [&](const ScriptScan& sc, int owner) {
        if (!sc.ok || sc.uses_rng) return false;
        for (u16 w : sc.writes) {
            if ((w >> 14) > 1u) return false; // writes host segment
            const auto it = reader_owner.find(w);
            if (it != reader_owner.end() && it->second != owner) return false;
        }
        return true;
    };

    const u16 time_opnd = time_cell_ >= 0 ? u16((2u << 14) | u32(time_cell_)) : u16(0xFFFFu);
    for (size_t m = 0; m < script_.models.size(); ++m) {
        if (script_.models[m].tick < 0) continue;
        const ScriptScan& sc = tick_scans[m];
        if (!sc.uses_cb || !writes_self_only(sc, int(m))) continue;
        bool reads_time = false;
        if (time_cell_ >= 0) {
            for (u16 r : sc.reads)
                if (r == time_opnd) { reads_time = true; break; }
        }
        if (reads_time) continue;
        TickMeta& tm = tick_meta_[m];
        tm.sleepable = true;
        tm.writes = sc.writes;
        std::sort(tm.writes.begin(), tm.writes.end());
        tm.writes.erase(std::unique(tm.writes.begin(), tm.writes.end()), tm.writes.end());
    }
    for (Animated& a : models_) {
        if (a.model >= script_.models.size() || script_.models[a.model].draw < 0) {
            a.draw_independent = true;
        } else {
            a.draw_independent = writes_self_only(draw_scans[a.model], int(a.model));
        }
    }
}

void AnimatedModels::fill_fast_cars(std::span<const CarState> cars) {
    fast_cars_.resize(cars.size());
    for (size_t i = 0; i < cars.size(); ++i) {
        const CarState& c = cars[i];
        fast_cars_[i] = {c.position.x, c.position.y, c.position.z, c.velocity.x, c.velocity.y, c.velocity.z};
    }
}

AnimatedModels::Making AnimatedModels::begin(ByteSpan set, float color_scale, const gt3r::gtm1::Options& decode) {
    Making m;
    const auto make = [set, color_scale, decode, beside = m.beside_] {
        gt3r::render::DeferredUploads none;
        const gt3r::render::DeferredUploads::Scope scope(none); // (the scripts are left to the caller)
        return AnimatedModels(set, color_scale, decode, beside.get());
    };
    // (beside the scenery, the allocator holds 40 to 150 MB more on Grand Canyon: not under 8 GB, which a device reports as a little less)
    if (std::thread::hardware_concurrency() >= 4 && SDL_GetSystemRAM() >= 7 * 1024) try {
            m.made_ = std::async(std::launch::async, make);
            return m;
        } catch (const std::system_error&) {
        }
    m.made_ = std::async(std::launch::deferred, make);
    return m;
}

std::vector<u32> AnimatedModels::models() const {
    std::vector<u32> out;
    for (const Animated& a : models_) out.push_back(a.model);
    return out;
}

// The questions of a course's people (docs/formats/course.md): 0 the distance to the nearest
// car, 1 the time until one is level with the place, 2 the nearest car's bearing from the
// person's facing.
float AnimatedModels::ask_fast(u32 id, std::span<const u32> cells, std::span<const FastCar> cars) {
    if (cells.size() < 3 || id > 2) return 0;
    const float x = as_f(cells[0]), y = as_f(cells[1]), z = as_f(cells[2]);
    if (id == 1) {
        float soonest = 1e9f;
        for (const FastCar& c : cars) {
            const float dx = x - c.px, dy = y - c.py, dz = z - c.pz;
            const float closing = c.vx * dx + c.vy * dy + c.vz * dz;
            if (std::fabs(closing) > 1e-3f) {
                const float t = (dx * dx + dy * dy + dz * dz) / closing;
                if (std::fabs(t) < std::fabs(soonest)) soonest = t;
            }
        }
        return soonest;
    }
    float nearest2 = 1e18f;
    size_t best = cars.size();
    float bdx = 0, bdz = 0;
    for (size_t i = 0; i < cars.size(); ++i) {
        const FastCar& c = cars[i];
        const float dx = x - c.px, dy = y - c.py, dz = z - c.pz;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < nearest2) {
            nearest2 = d2;
            best = i;
            bdx = dx, bdz = dz;
        }
    }
    if (id == 0) return best < cars.size() ? std::sqrt(nearest2) : 1e9f;
    if (best < cars.size() && cells.size() >= 6) {
        const float fc = as_f(cells[3]), fs = as_f(cells[5]);
        return std::atan2(-bdx * fs + bdz * fc, -bdx * fc - bdz * fs);
    }
    return 0.0f;
}

void AnimatedModels::restart() {
    if (script_.empty()) return;
    state_ = mdls::ScriptState(script_);
    time_ = 0;
    for (TickMeta& tm : tick_meta_) tm.idle = false;
    std::fill(posed_mask_.begin(), posed_mask_.end(), u8(0));
    const mdls::ScriptCallback none = [](u32, std::span<const u32>) { return 1e9f; };
    for (const mdls::Script::Entries& e : script_.models)
        if (e.setup >= 0) mdls::run_script(script_, e.setup, state_, none);
}

void AnimatedModels::tick(float seconds, std::span<const CarState> cars) {
    if (script_.empty()) return;
    // The time in whole milliseconds, moved on by each step's own.
    time_ += std::trunc(double(seconds) * 1000.0);
    state_.set_host(time_cell_, u32(s32(time_)));
    state_.set_host_f(step_cell_, seconds);
    fill_fast_cars(cars);
    const std::span<const FastCar> fcars(fast_cars_);
    const bool can_sleep = !fcars.empty() && seconds <= 0.1f;
    auto read_cell = [&](u16 opnd) -> u32 {
        const u32 seg = opnd >> 14, cell = opnd & 0x3FFFu;
        if (seg == 0) return cell < state_.registers.size() ? state_.registers[cell] : 0u;
        if (seg == 1) return cell < state_.second.size() ? state_.second[cell] : 0u;
        return 0u;
    };
    const mdls::ScriptCallback plain_cb = [&](u32 id, std::span<const u32> cells) { return ask_fast(id, cells, fcars); };
    constexpr float kWakeMargin = 220.0f;
    for (size_t m = 0; m < script_.models.size(); ++m) {
        const s32 entry = script_.models[m].tick;
        if (entry < 0) continue;
        if (!can_sleep || m >= tick_meta_.size() || !tick_meta_[m].sleepable) {
            mdls::run_script(script_, entry, state_, plain_cb);
            continue;
        }
        TickMeta& tm = tick_meta_[m];
        if (tm.idle) {
            float min_d2 = 1e30f;
            for (const FastCar& c : fcars) {
                const float dx = tm.cx - c.px, dy = tm.cy - c.py, dz = tm.cz - c.pz;
                const float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < min_d2) min_d2 = d2;
            }
            if (min_d2 > tm.wake_r2) continue;
            tm.idle = false;
        }
        tick_snap_.resize(tm.writes.size());
        for (size_t k = 0; k < tm.writes.size(); ++k) tick_snap_[k] = read_cell(tm.writes[k]);
        u32 q_count = 0;
        float q_lo[3] = {1e30f, 1e30f, 1e30f}, q_hi[3] = {-1e30f, -1e30f, -1e30f};
        const mdls::ScriptCallback track_cb = [&](u32 id, std::span<const u32> cells) {
            if (cells.size() >= 3 && id <= 2) {
                const float q[3] = {as_f(cells[0]), as_f(cells[1]), as_f(cells[2])};
                for (int j = 0; j < 3; ++j) {
                    if (q[j] < q_lo[j]) q_lo[j] = q[j];
                    if (q[j] > q_hi[j]) q_hi[j] = q[j];
                }
                ++q_count;
            }
            return ask_fast(id, cells, fcars);
        };
        mdls::run_script(script_, entry, state_, track_cb);
        bool changed = false;
        for (size_t k = 0; k < tm.writes.size(); ++k) {
            if (read_cell(tm.writes[k]) != tick_snap_[k]) {
                changed = true;
                break;
            }
        }
        if (!changed && q_count > 0) {
            const float cx = 0.5f * (q_lo[0] + q_hi[0]);
            const float cy = 0.5f * (q_lo[1] + q_hi[1]);
            const float cz = 0.5f * (q_lo[2] + q_hi[2]);
            const float ex = q_hi[0] - cx, ey = q_hi[1] - cy, ez = q_hi[2] - cz;
            const float wake_r = kWakeMargin + std::sqrt(ex * ex + ey * ey + ez * ez);
            const float wake_r2 = wake_r * wake_r;
            float min_d2 = 1e30f;
            for (const FastCar& c : fcars) {
                const float dx = cx - c.px, dy = cy - c.py, dz = cz - c.pz;
                const float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < min_d2) min_d2 = d2;
            }
            if (min_d2 > wake_r2) {
                tm.cx = cx, tm.cy = cy, tm.cz = cz;
                tm.wake_r2 = wake_r2;
                tm.idle = true;
            }
        }
    }
}

// The registers' matrix commands in program order, as the draw program applies them to its matrix
// (each multiplies it from the left, as 0x10 .. 0x16 do): 0x44 a 4 x 4 matrix (16 cells), 0x45
// translate (3), 0x46 scale (3), 0x48 a turn by an angle in degrees about an axis (4 cells: the angle,
// then the axis: builtin_ra, rx, ry, rz), 0x49 / 0x4A / 0x4B a turn about x / y / z (degrees).
std::array<float, 16> AnimatedModels::move_matrix(std::span<const Move> moves) const {
    auto f = [&](int cell) { return cell >= 0 && size_t(cell) < state_.registers.size() ? state_.register_f(u32(cell)) : 0.0f; };
    constexpr float kRad = 3.14159265f / 180.0f;
    Mat out = kId;
    for (const Move& mv : moves) {
        Mat r = kId;
        switch (mv.op) {
        case 0x44:
            for (int k = 0; k < 16; ++k) r[size_t(k)] = f(mv.cell + k);
            break;
        case 0x45: r[12] = f(mv.cell), r[13] = f(mv.cell + 1), r[14] = f(mv.cell + 2); break;
        case 0x46: r[0] = f(mv.cell), r[5] = f(mv.cell + 1), r[10] = f(mv.cell + 2); break;
        case 0x48: r = rotation(f(mv.cell + 1), f(mv.cell + 2), f(mv.cell + 3), f(mv.cell) * kRad); break;
        case 0x49: r = rotation(1, 0, 0, f(mv.cell) * kRad); break;
        case 0x4A: r = rotation(0, 1, 0, f(mv.cell) * kRad); break;
        case 0x4B: r = rotation(0, 0, 1, f(mv.cell) * kRad); break;
        default: break;
        }
        out = mul(r, out);
    }
    return out;
}

void AnimatedModels::pose_one(size_t i) {
    const Animated& a = models_[i];
    Pose& p = poses_[i];
    if (script_.models[a.model].draw >= 0) {
        const std::span<const FastCar> fcars(fast_cars_);
        const mdls::ScriptCallback cb = [&](u32 id, std::span<const u32> cells) { return ask_fast(id, cells, fcars); };
        mdls::run_script(script_, script_.models[a.model].draw, state_, cb);
    }
    p.key = -1;
    // A switch value without a case draws nothing.
    int k = a.switch_cell >= 0 && a.layers.empty() ? state_.register_i(u32(a.switch_cell)) : 0;
    if (a.switch2_cell >= 0) {
        const int kb = state_.register_i(u32(a.switch2_cell));
        if (k < 0 || kb < 0 || kb >= a.cases2 || size_t(k) >= a.keys.size() / size_t(a.cases2)) return;
        k = k * a.cases2 + kb;
    }
    if (k < 0 || size_t(k) >= a.keys.size() || !a.keys[size_t(k)].valid) return;
    auto weight = [&](int cell) { return cell >= 0 ? std::clamp(state_.register_f(u32(cell)), 0.0f, 1.0f) : 0.0f; };
    p.key = k;
    p.weight = a.layers.empty() ? weight(a.weight_cell) : 0.0f;
    p.layers.clear();
    for (const Layer& l : a.layers) p.layers.push_back({state_.register_i(u32(l.switch_cell)), weight(l.weight_cell)});
    // The model moved and turned as its program asks by the registers (row vectors: v' = v M). The shapes as decoded
    // stand where the program's matrix put them without the moves: taken back into the frame the moves turn in (the
    // matrix at the first move), moved, and put back.
    if (!a.moves.empty()) p.move = mul(mul(a.pivot_inverse, move_matrix(a.moves)), a.pivot);
}

void AnimatedModels::begin_pose(std::span<const CarState> cars) {
    fill_fast_cars(cars);
    poses_.resize(models_.size());
    posed_mask_.assign(models_.size(), 0);
    for (size_t i = 0; i < models_.size(); ++i) {
        if (!models_[i].draw_independent) {
            pose_one(i);
            posed_mask_[i] = 1;
        }
    }
}

void AnimatedModels::pose_wanted(std::span<const u8> wanted) {
    if (poses_.size() != models_.size()) poses_.resize(models_.size());
    if (posed_mask_.size() != models_.size()) posed_mask_.assign(models_.size(), 0);
    for (size_t i = 0; i < models_.size(); ++i) {
        if (posed_mask_[i]) continue;
        const Animated& a = models_[i];
        if (!wanted.empty() && (a.model >= wanted.size() || !wanted[a.model])) continue;
        pose_one(i);
        posed_mask_[i] = 1;
    }
}

void AnimatedModels::pose(std::span<const CarState> cars) {
    fill_fast_cars(cars);
    poses_.resize(models_.size());
    posed_mask_.assign(models_.size(), 1);
    for (size_t i = 0; i < models_.size(); ++i) pose_one(i);
}

void AnimatedModels::build(std::vector<scene::Mesh>& out, std::span<const u8> wanted) const {
    for (size_t i = 0; i < models_.size() && i < poses_.size(); ++i) {
        const Animated& a = models_[i];
        const Pose& p = poses_[i];
        if (p.key < 0 || (!wanted.empty() && (a.model >= wanted.size() || !wanted[a.model]))) continue;
        const Key& key = a.keys[size_t(p.key)];
        scene::Mesh mesh = key.first;
        // Vertex by vertex from `from` toward what it is at `end`, by the weight.
        auto toward = [&](const scene::Mesh& from_mesh, const scene::Mesh& end, float w) {
            for (size_t v = 0; v < mesh.vertices.size(); ++v) {
                scene::Vertex& vx = mesh.vertices[v];
                const scene::Vertex &from = from_mesh.vertices[v], &to = end.vertices[v];
                for (int j = 0; j < 3; ++j) vx.pos[j] += (to.pos[j] - from.pos[j]) * w, vx.normal[j] += (to.normal[j] - from.normal[j]) * w;
                for (int j = 0; j < 2; ++j) vx.uv[j] += (to.uv[j] - from.uv[j]) * w;
                if (from.color == to.color) continue;
                u32 color = 0;
                for (int j = 0; j < 32; j += 8) {
                    const float c = float((vx.color >> j) & 0xFF) + (float((to.color >> j) & 0xFF) - float((from.color >> j) & 0xFF)) * w;
                    color |= u32(std::clamp(std::lround(c), 0L, 255L)) << j;
                }
                vx.color = color;
            }
        };
        if (a.layers.empty() && p.weight > 0 && !key.deltas.empty()) {
            const float w = p.weight;
            const scene::Vertex* src = key.first.vertices.data();
            const scene::Vertex* endv = key.second.vertices.data();
            scene::Vertex* dst = mesh.vertices.data();
            for (const MorphDelta& d : key.deltas) {
                scene::Vertex& vx = dst[d.idx];
                const scene::Vertex& f = src[d.idx];
                vx.pos[0] = f.pos[0] + d.dp[0] * w;
                vx.pos[1] = f.pos[1] + d.dp[1] * w;
                vx.pos[2] = f.pos[2] + d.dp[2] * w;
                vx.normal[0] = f.normal[0] + d.dn[0] * w;
                vx.normal[1] = f.normal[1] + d.dn[1] * w;
                vx.normal[2] = f.normal[2] + d.dn[2] * w;
                vx.uv[0] = f.uv[0] + d.duv[0] * w;
                vx.uv[1] = f.uv[1] + d.duv[1] * w;
                if (d.has_color) {
                    const u32 fc = f.color, tc = endv[d.idx].color;
                    u32 color = 0;
                    for (int j = 0; j < 32; j += 8) {
                        const int c0 = int((fc >> j) & 0xFF), c1 = int((tc >> j) & 0xFF);
                        color |= u32(std::clamp(c0 + int(std::lround(float(c1 - c0) * w)), 0, 255)) << j;
                    }
                    vx.color = color;
                }
            }
        }
        // (A layer's vertices are its own: what each changes of the first cases' model adds up.)
        for (size_t l = 0; l < a.layers.size() && l < p.layers.size(); ++l) {
            const auto [c, w] = p.layers[l];
            if (c < 0 || size_t(c) >= a.layers[l].keys.size()) continue;
            const Key& lk = a.layers[l].keys[size_t(c)];
            toward(key.first, lk.first, 1), toward(lk.first, lk.second, w);
        }
        if (!a.moves.empty()) {
            const std::array<float, 16>& m = p.move;
            for (scene::Vertex& v : mesh.vertices) {
                const float q[3] = {v.pos[0], v.pos[1], v.pos[2]}, n[3] = {v.normal[0], v.normal[1], v.normal[2]};
                for (int j = 0; j < 3; ++j) {
                    v.pos[j] = q[0] * m[size_t(j)] + q[1] * m[size_t(4 + j)] + q[2] * m[size_t(8 + j)] + m[size_t(12 + j)];
                    v.normal[j] = n[0] * m[size_t(j)] + n[1] * m[size_t(4 + j)] + n[2] * m[size_t(8 + j)];
                }
            }
        }
        out.push_back(std::move(mesh));
    }
}

void AnimatedModels::sync_gpu(gt3r::render::GpuModel& static_gpu, gt3r::render::GpuModel& morph_gpu, GpuCache& cache,
                              std::span<const u8> wanted, gt3r::render::GpuModel* layered_gpu) const {
    const size_t n = std::min(models_.size(), poses_.size());
    if (n == 0) return;
    auto morph_sparse = [](scene::Vertex* dst, const Key& key, float w) {
        const scene::Vertex* src = key.first.vertices.data();
        const scene::Vertex* endv = key.second.vertices.data();
        for (const MorphDelta& d : key.deltas) {
            scene::Vertex& vx = dst[d.idx];
            const scene::Vertex& f = src[d.idx];
            vx.pos[0] = f.pos[0] + d.dp[0] * w;
            vx.pos[1] = f.pos[1] + d.dp[1] * w;
            vx.pos[2] = f.pos[2] + d.dp[2] * w;
            vx.normal[0] = f.normal[0] + d.dn[0] * w;
            vx.normal[1] = f.normal[1] + d.dn[1] * w;
            vx.normal[2] = f.normal[2] + d.dn[2] * w;
            vx.uv[0] = f.uv[0] + d.duv[0] * w;
            vx.uv[1] = f.uv[1] + d.duv[1] * w;
            if (d.has_color) {
                const u32 fc = f.color, tc = endv[d.idx].color;
                u32 color = 0;
                for (int j = 0; j < 32; j += 8) {
                    const int c0 = int((fc >> j) & 0xFF), c1 = int((tc >> j) & 0xFF);
                    color |= u32(std::clamp(c0 + int(std::lround(float(c1 - c0) * w)), 0, 255)) << j;
                }
                vx.color = color;
            }
        }
    };
    auto apply_layers = [](scene::Vertex* dst, size_t nv, const Key& base, const Animated& a, const Pose& p) {
        std::memcpy(dst, base.first.vertices.data(), nv * sizeof(scene::Vertex));
        auto toward_buf = [&](const scene::Mesh& from_mesh, const scene::Mesh& end, float w) {
            for (size_t v = 0; v < nv; ++v) {
                scene::Vertex& vx = dst[v];
                const scene::Vertex &from = from_mesh.vertices[v], &to = end.vertices[v];
                for (int j = 0; j < 3; ++j) vx.pos[j] += (to.pos[j] - from.pos[j]) * w, vx.normal[j] += (to.normal[j] - from.normal[j]) * w;
                for (int j = 0; j < 2; ++j) vx.uv[j] += (to.uv[j] - from.uv[j]) * w;
                if (from.color == to.color) continue;
                u32 color = 0;
                for (int j = 0; j < 32; j += 8) {
                    const float c = float((vx.color >> j) & 0xFF) + (float((to.color >> j) & 0xFF) - float((from.color >> j) & 0xFF)) * w;
                    color |= u32(std::clamp(std::lround(c), 0L, 255L)) << j;
                }
                vx.color = color;
            }
        };
        for (size_t l = 0; l < a.layers.size() && l < p.layers.size(); ++l) {
            const auto [c, w] = p.layers[l];
            if (c < 0 || size_t(c) >= a.layers[l].keys.size()) continue;
            const Key& lk = a.layers[l].keys[size_t(c)];
            toward_buf(base.first, lk.first, 1.0f), toward_buf(lk.first, lk.second, w);
        }
    };

    // One-time pre-upload of all (model, key) meshes into static_gpu (never uploaded again),
    // morph_gpu (GPU-morphed on GLES for zero per-frame uploads; CPU fallback otherwise), and
    // layered_gpu (CPU-morphed multi-layer models kept isolated from morph_gpu).
    if (!cache.valid || cache.slots.size() != models_.size()) {
        const size_t total_models = models_.size();
        cache.is_morph.assign(total_models, 0);
        cache.is_layered.assign(total_models, 0);
        cache.active_key.assign(total_models, -1);
        cache.move.assign(total_models, kId);
        cache.slots.clear();
        cache.slots.resize(total_models);
        cache.morph_verts.clear();
        cache.layered_verts.clear();
        bool any_layers = false;
        for (const Animated& a : models_)
            if (!a.layers.empty()) any_layers = true;
        // When a separate layered_gpu is supplied, layered models never disable GPU morphing.
        const bool separate_layered = layered_gpu != nullptr && any_layers;
        cache.gpu_morph = (!any_layers || separate_layered) && morph_gpu.context() && morph_gpu.context()->gles_morph();
        std::vector<scene::Mesh> static_meshes, morph_first, morph_second, layered_meshes;
        for (size_t i = 0; i < total_models; ++i) {
            const Animated& a = models_[i];
            const bool is_layered = separate_layered && !a.layers.empty();
            bool morph = !is_layered && !a.layers.empty();
            if (!is_layered && !morph) {
                for (const Key& k : a.keys)
                    if (k.has_deltas) {
                        morph = true;
                        break;
                    }
            }
            cache.is_layered[i] = is_layered ? 1 : 0;
            cache.is_morph[i] = morph ? 1 : 0;
            cache.slots[i].resize(a.keys.size());
            for (size_t k = 0; k < a.keys.size(); ++k) {
                const Key& key = a.keys[k];
                if (!key.valid || key.first.vertices.empty()) continue;
                GpuCache::KeySlot& slot = cache.slots[i][k];
                if (is_layered) {
                    slot.mesh_idx = u32(layered_meshes.size());
                    slot.vert_count = u32(key.first.vertices.size());
                    slot.vert_offset = u32(cache.layered_verts.size());
                    cache.layered_verts.insert(cache.layered_verts.end(), key.first.vertices.begin(), key.first.vertices.end());
                    layered_meshes.push_back(key.first);
                } else if (!morph) {
                    slot.mesh_idx = u32(static_meshes.size());
                    if (cache.gpu_morph) {
                        static_meshes.push_back(std::move(key.first));
                        key.second = {};
                        std::vector<MorphDelta>().swap(key.deltas);
                    } else {
                        static_meshes.push_back(key.first);
                    }
                } else {
                    slot.mesh_idx = u32(morph_first.size());
                    slot.vert_count = u32(key.first.vertices.size());
                    if (cache.gpu_morph) {
                        // Move CPU key meshes directly into upload staging to avoid doubling peak RAM
                        // on courses with large GPU morph buffers (e.g. Grand Canyon's 476 models).
                        if (key.second.vertices.size() == key.first.vertices.size()) {
                            morph_first.push_back(std::move(key.first));
                            morph_second.push_back(std::move(key.second));
                        } else {
                            morph_second.push_back(key.first);
                            morph_first.push_back(std::move(key.first));
                            key.second = {};
                        }
                        std::vector<MorphDelta>().swap(key.deltas);
                    } else {
                        slot.vert_offset = u32(cache.morph_verts.size());
                        cache.morph_verts.insert(cache.morph_verts.end(), key.first.vertices.begin(), key.first.vertices.end());
                        morph_first.push_back(key.first);
                    }
                }
            }
        }
        if (!static_meshes.empty()) {
            static_gpu.update_geometry(static_meshes);
            static_meshes.clear();
            static_meshes.shrink_to_fit();
            for (size_t i = 0; i < total_models; ++i) {
                if (cache.is_morph[i] || cache.is_layered[i]) continue;
                for (size_t k = 0; k < cache.slots[i].size(); ++k) {
                    const u32 midx = cache.slots[i][k].mesh_idx;
                    if (midx == GpuCache::kNoMesh) continue;
                    const Key& key = models_[i].keys[k];
                    static_gpu.set_mesh_bounds(midx, {key.union_center[0], key.union_center[1], key.union_center[2]},
                                               key.union_radius);
                    static_gpu.set_mesh_hidden(midx, true);
                }
            }
        }
        if (!morph_first.empty()) {
            if (cache.gpu_morph) morph_gpu.update_morph_geometry(morph_first, morph_second);
            else morph_gpu.update_geometry(morph_first);
            morph_first.clear();
            morph_first.shrink_to_fit();
            morph_second.clear();
            morph_second.shrink_to_fit();
            for (size_t i = 0; i < total_models; ++i) {
                if (!cache.is_morph[i]) continue;
                for (size_t k = 0; k < cache.slots[i].size(); ++k) {
                    const u32 midx = cache.slots[i][k].mesh_idx;
                    if (midx == GpuCache::kNoMesh) continue;
                    const Key& key = models_[i].keys[k];
                    morph_gpu.set_mesh_bounds(midx, {key.union_center[0], key.union_center[1], key.union_center[2]},
                                              key.union_radius);
                    morph_gpu.set_mesh_hidden(midx, true);
                }
            }
        }
        if (layered_gpu && !layered_meshes.empty()) {
            layered_gpu->update_geometry(layered_meshes);
            layered_meshes.clear();
            layered_meshes.shrink_to_fit();
            for (size_t i = 0; i < total_models; ++i) {
                if (!cache.is_layered[i]) continue;
                for (size_t k = 0; k < cache.slots[i].size(); ++k) {
                    const u32 midx = cache.slots[i][k].mesh_idx;
                    if (midx == GpuCache::kNoMesh) continue;
                    const Key& key = models_[i].keys[k];
                    layered_gpu->set_mesh_bounds(midx, {key.union_center[0], key.union_center[1], key.union_center[2]},
                                                 key.union_radius);
                    layered_gpu->set_mesh_hidden(midx, true);
                }
            }
        }
        cache.valid = true;
    }

    // Per-frame fast path: toggle hidden flag on key switch, update MeshInfo::transform on move,
    // update GPU morph weight (0 uploads!) on GLES, or upload only dirty vertex ranges on CPU fallback / layered_gpu.
    u32 morph_dirty_lo = ~0u, morph_dirty_hi = 0;
    bool layered_dirty = false;
    for (size_t i = 0; i < n; ++i) {
        const Animated& a = models_[i];
        const bool want = wanted.empty() || (a.model < wanted.size() && wanted[a.model] != 0);
        if (!want) continue;
        const Pose& p = poses_[i];
        const bool is_layered = cache.is_layered[i] != 0 && layered_gpu != nullptr;
        const bool is_morph = cache.is_morph[i] != 0;
        gt3r::render::GpuModel& dst = is_layered ? *layered_gpu : is_morph ? morph_gpu : static_gpu;
        int k_new = -1;
        if (p.key >= 0 && size_t(p.key) < cache.slots[i].size() && cache.slots[i][size_t(p.key)].mesh_idx != GpuCache::kNoMesh)
            k_new = p.key;
        const int k_old = cache.active_key[i];
        const bool switched = k_new != k_old;
        if (switched) {
            if (k_old >= 0) dst.set_mesh_hidden(cache.slots[i][size_t(k_old)].mesh_idx, true);
            if (k_new >= 0) dst.set_mesh_hidden(cache.slots[i][size_t(k_new)].mesh_idx, false);
            cache.active_key[i] = k_new;
        }
        if (k_new < 0) continue;
        GpuCache::KeySlot& slot = cache.slots[i][size_t(k_new)];
        if (!a.moves.empty() && (switched || p.move != cache.move[i])) {
            cache.move[i] = p.move;
            dst.set_mesh_transform(slot.mesh_idx, gt3r::render::Mat4::from(p.move));
        }
        if (is_layered) {
            const Key& key = a.keys[size_t(k_new)];
            if (p.layers != slot.layers) {
                apply_layers(cache.layered_verts.data() + slot.vert_offset, slot.vert_count, key, a, p);
                slot.layers = p.layers;
                layered_dirty = true;
            }
            continue;
        }
        if (!is_morph) continue;
        const Key& key = a.keys[size_t(k_new)];
        if (cache.gpu_morph) {
            const float w = !key.has_deltas ? 0.0f : p.weight;
            if (switched || std::fabs(w - slot.weight) > 1e-5f) {
                slot.weight = w;
                morph_gpu.set_mesh_morph_weight(slot.mesh_idx, w);
            }
        } else if (a.layers.empty()) {
            if (key.has_deltas && std::fabs(p.weight - slot.weight) > 1e-5f) {
                morph_sparse(cache.morph_verts.data() + slot.vert_offset, key, p.weight);
                slot.weight = p.weight;
                morph_dirty_lo = std::min(morph_dirty_lo, slot.vert_offset);
                morph_dirty_hi = std::max(morph_dirty_hi, slot.vert_offset + slot.vert_count);
            }
        } else if (p.layers != slot.layers) {
            apply_layers(cache.morph_verts.data() + slot.vert_offset, slot.vert_count, key, a, p);
            slot.layers = p.layers;
            morph_dirty_lo = std::min(morph_dirty_lo, slot.vert_offset);
            morph_dirty_hi = std::max(morph_dirty_hi, slot.vert_offset + slot.vert_count);
        }
    }
    if (morph_dirty_lo < morph_dirty_hi && !cache.morph_verts.empty()) {
        const u32 count = morph_dirty_hi - morph_dirty_lo;
        if (morph_dirty_lo == 0 && count == u32(cache.morph_verts.size()))
            morph_gpu.update_vertices(cache.morph_verts);
        else
            morph_gpu.update_vertex_range(cache.morph_verts.data() + morph_dirty_lo, morph_dirty_lo, count);
    }
    if (layered_dirty && layered_gpu && !cache.layered_verts.empty()) {
        layered_gpu->update_vertices(cache.layered_verts);
    }
}

std::vector<scene::Mesh> AnimatedModels::meshes(std::span<const CarState> cars) {
    pose(cars);
    std::vector<scene::Mesh> out;
    out.reserve(models_.size());
    build(out, {});
    return out;
}

} // namespace gt4r::race

// Draws a run of Hytale's draw calls into one eye, then the whole run into the
// other. Switching framebuffers is one of the slowest things to ask of a
// graphics driver, and drawing each call for both eyes on the spot switches
// once per call. A run switches once.
//
// While a run is open, Hytale may only bind vertex arrays and uniform buffers
// and set uniforms: those are written down here, in order, between the draws.
// Anything else has to end the run first (see call_guard.h), so that the second
// eye is drawn with exactly the state the first one was.
#pragma once

#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace hvr {

// How a uniform was set: which glUniform function.
enum class UniformKind : uint8_t { None, Matrix4, F1, F2, F3, F4, I1, I2, I3, I4 };
inline int uniform_values(UniformKind kind) {
    switch (kind) {
        case UniformKind::Matrix4: return 16;
        case UniformKind::F4: case UniformKind::I4: return 4;
        case UniformKind::F3: case UniformKind::I3: return 3;
        case UniformKind::F2: case UniformKind::I2: return 2;
        case UniformKind::F1: case UniformKind::I1: return 1;
        default: return 0;
    }
}

struct UniformValue {
    UniformKind kind = UniformKind::None;  // None: not known
    uint32_t run = 0;                      // the run that already kept its old value
    uint32_t data[16] = {};                // floats or ints, as they are in memory
};

struct UniformRange {
    uint32_t buffer = 0;
    int64_t offset = 0, size = -1;  // size -1: the whole buffer
};

struct BatchedDraw {
    void (*draw)(const BatchedDraw&) = nullptr;  // makes the call again; null when it can't be put off
    uint32_t mode = 0, type = 0;
    int32_t count = 0, base = 0, instances = 1, first = 0;
    const void* indices = nullptr;
};

class DrawBatch {
public:
    static constexpr int kLocations = 256, kRanges = 16;
    static constexpr size_t kMaxSteps = 2048;

    bool open() const { return open_; }
    int draws() const { return draws_; }
    bool full() const { return steps_.size() >= kMaxSteps; }

    void begin() {
        open_ = true;
        ++run_;
        draws_ = 0;
        start_.clear();
        steps_.clear();
        for (bool& kept : range_kept_) kept = false;
        vertex_array_kept_ = false;
    }
    void add(const BatchedDraw& draw) {
        step(steps_, Step::Draw).draw = draw;
        ++draws_;
    }
    void vertex_array(uint32_t before, uint32_t now) {
        if (!vertex_array_kept_) {
            vertex_array_kept_ = true;
            step(start_, Step::VertexArray).index = static_cast<int32_t>(before);
        }
        step(steps_, Step::VertexArray).index = static_cast<int32_t>(now);
    }
    void range(int index, const UniformRange& before, const UniformRange& now) {
        if (!range_kept_[index]) {
            range_kept_[index] = true;
            Step& s = step(start_, Step::Range);
            s.index = index;
            s.range = before;
        }
        Step& s = step(steps_, Step::Range);
        s.index = index;
        s.range = now;
    }

    // Hytale is about to set a uniform of the program in use. False when the run
    // has to end first (then call this again).
    bool uniform(uint32_t program, int location, UniformKind kind, const void* value) {
        if (location < 0) return true;  // OpenGL ignores those
        if (location >= kLocations) return !open_;
        if (program != last_program_ || !last_) {
            last_ = &values_[program];
            last_program_ = program;
            if (last_->empty()) last_->resize(kLocations);
        }
        UniformValue& known = (*last_)[static_cast<size_t>(location)];
        const size_t bytes = static_cast<size_t>(uniform_values(kind)) * 4;
        if (open_) {
            if (known.kind == UniformKind::None) return false;  // what it was isn't known
            if (known.kind == kind && std::memcmp(known.data, value, bytes) == 0) return true;
            if (known.run != run_) {
                known.run = run_;
                keep(start_, location, known);
            }
        }
        known.kind = kind;
        std::memcpy(known.data, value, bytes);
        if (open_) keep(steps_, location, known);
        return true;
    }
    // Uniforms set in ways we don't follow. Only between runs.
    void forget_uniforms(uint32_t program) {
        if (last_program_ == program) last_ = nullptr;
        values_.erase(program);
    }
    void forget_uniforms() {
        last_ = nullptr;
        values_.clear();
    }

    // Ends the run, making its draws again with the state each was made with.
    // Leaves everything as it was. `gl` makes the calls.
    template <typename Gl>
    void replay(Gl&& gl) {
        if (!open_) return;
        open_ = false;
        for (const std::vector<Step>* list : {&start_, &steps_}) {
            for (const Step& s : *list) {
                switch (s.kind) {
                    case Step::VertexArray: gl.vertex_array(static_cast<uint32_t>(s.index)); break;
                    case Step::Range: gl.range(s.index, s.range); break;
                    case Step::Uniform: gl.uniform(s.index, s.uniform_kind, s.value); break;
                    case Step::Draw: s.draw.draw(s.draw); break;
                }
            }
        }
    }

private:
    struct Step {
        enum Kind : uint8_t { VertexArray, Range, Uniform, Draw } kind;
        UniformKind uniform_kind;
        int32_t index;
        union {
            uint32_t value[16];
            UniformRange range;
            BatchedDraw draw;
        };
        Step() : kind(Draw), uniform_kind(UniformKind::None), index(0), value{} {}
    };
    static Step& step(std::vector<Step>& list, typename Step::Kind kind) {
        Step& s = list.emplace_back();
        s.kind = kind;
        return s;
    }
    static void keep(std::vector<Step>& list, int location, const UniformValue& value) {
        Step& s = step(list, Step::Uniform);
        s.index = location;
        s.uniform_kind = value.kind;
        std::memcpy(s.value, value.data, sizeof(s.value));
    }

    bool open_ = false;
    int draws_ = 0;
    uint32_t run_ = 0;
    std::vector<Step> start_;  // what the state was when the run began, for what changed since
    std::vector<Step> steps_;
    bool range_kept_[kRanges] = {}, vertex_array_kept_ = false;
    std::unordered_map<uint32_t, std::vector<UniformValue>> values_;
    std::vector<UniformValue>* last_ = nullptr;
    uint32_t last_program_ = 0;
};

}  // namespace hvr

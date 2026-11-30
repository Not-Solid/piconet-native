#pragma once
// fzr::forms: THE ONE MAKER OF THE DRAWS' SHADER FORMS (render1 step 10 (b) row 1, "the Program-keyed T maker"; plan 6.2 row 1:
// T is the normal path). Every pipeline of a generated form (the model engine's route and the preparation walk through gen.cpp's
// make(), the immediate packets through imm_forms.cpp's make_gx) is made HERE, by the text back end T (text.hpp) through its one
// seam gx::create_pipeline_text: the draw's PipelineConfig is read ONCE into the Program (uber::program_from_gx), the text's Class
// and the Fixed state, and T writes the text from the Program. T's text IS G's text for the same state (text.hpp: by
// construction, proven word for word in step 1), so the WGSL, the Dawn cache's entries and the pictures are what the generator's
// own maker (create_pipeline_gen, deleted with this file's arrival) made: a run on a warm cache adds nothing to it.
// AURORA_FZR_FORMS_CHECK=1 (a test): each form's T text compared with the generator's for the same state, counted in line().
#include <cstdint>
#include <string>
#include <string_view>

#include <aurora/gpu.hpp>

namespace aurora::gx {
struct PipelineConfig;
}
namespace aurora::gfx {
struct RenderTargetLayout;
}
namespace aurora::fzr::uber {
struct Program;
}
namespace aurora::fzr::text {
struct Class;
struct Fixed;
}
namespace aurora::fzr::forms {
// the Program, the Class and the Fixed state of a draw's config under a form's ask (GenForm ask bits)
void parts_of(const gx::PipelineConfig& config, uint32_t ask, uber::Program& program, text::Class& cls, text::Fixed& fixed) noexcept;
// THE MAKER: the form's pipeline for `config` under `head` / `ask` on `target`, drawn with `layout`. Empty: no form (an alpha
// pass first on this layout, no text for the state, or the device refused it: said here, with the device's words). `source`:
// the text made (empty when the PROGRAM KEY's table had it). `formKey`: the caller's key of the form (the model
// engine's shape key, the immediate route's key; 0 the sweep), named in the loud line.
// (render1 step 10 (2)) THE PROGRAM KEY: one pipeline for every config equal as a Program: the table is keyed by the Program's
// words, the Class and the Fixed state (packed field by field), the target layout's key, the head and the pipeline layout, which
// are all the text and the pipeline are made from. THE LOUD LINE: a pipeline made after THE LIFT (fzr::lifted, batch.hpp) is
// UNPREPARED: "[fzr-forms] UNPREPARED form K at frame F ..., compile T ms, by LABEL (total N)", counted in line(); it is still
// made and drawn true, never stood in for.
// Returned: the form's id on the Vulkan side (vk::tell_pipeline's key: its text and fixed state), null when there is no form.
// `layoutKind`: the bindings it is drawn with (0 the route's, 1 the engine's own: a part of the program key)
const void* make(const gx::PipelineConfig& config, const gfx::RenderTargetLayout& target, std::string_view head, uint32_t ask,
                 uint32_t layoutKind, const char* label, uint64_t formKey, std::string* source = nullptr);
void line() noexcept;  // the maker's counts since the start (forms made, Program-key hits, UNPREPARED; with the check: T == G / differ)
uint32_t unprepared() noexcept;  // forms made after the lift so far
}  // namespace aurora::fzr::forms

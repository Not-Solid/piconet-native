// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The C entry point (include/fzmode.h): the compile behind a catch of everything.
#include "fzmode.h"

#include <new>

#include "compiler.h"
#include "read.h"
#include "terms.h"

struct fzmode_result {
    bool ok = false;
    bool internal = false;
    std::vector<uint8_t> package;
    std::string hash, share;
    int64_t budget = 0;
    std::vector<std::pair<std::string, int>> errors, warnings;
    std::shared_ptr<fzmode::ModePackage> mode;
    std::string text, start, rules, refusal, pack;  // the last strings handed out by each call; the last refusal
    std::string source;                             // the text compiled, as read (fzmode_source)
    size_t sourceUnits = 0;
};

namespace {

int LineOf(const std::string& message) {
    if (message.compare(0, 5, "line ") != 0) return 0;
    return std::atoi(message.c_str() + 5);
}

void Fill(fzmode_result& r, const fzmode::ModeCompilation& c) {
    r.ok = c.Succeeded();
    if (c.Package) r.package = *c.Package;
    r.hash = c.Hash.value_or("");
    r.share = c.ShareCode.value_or("");
    r.budget = c.Budget;
    for (auto& e : c.Errors) r.errors.emplace_back(e, LineOf(e));
    for (auto& w : c.Warnings) r.warnings.emplace_back(w, LineOf(w));
    r.mode = c.Mode;
}

std::optional<std::vector<int>> Values(const int32_t* values, ptrdiff_t n) {
    if (n < 0) return std::nullopt;
    return std::vector<int>(values, values + n);
}

}  // namespace

extern "C" fzmode_result* fzmode_compile(const char* source, size_t length, fzmode_resolver resolver, void* user) {
    fzmode_result* r = new (std::nothrow) fzmode_result();
    if (!r) return nullptr;
    try {
        std::string text(source ? source : "", source ? length : 0);
        if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
        const std::u16string read = fzmode::Utf16(text);
        text = fzmode::Utf8(read);
        r->source = text, r->sourceUnits = read.size();
        const char* lib = nullptr;
        size_t libLength = 0;
        if (resolver && resolver(user, "std.fzmode", &lib, &libLength) && lib) {
            std::string library(lib, libLength);
            if (library.compare(0, 3, "\xEF\xBB\xBF") == 0) library.erase(0, 3);
            Fill(*r, fzmode::ModeCompiler::Compile(text, fzmode::Utf8(fzmode::Utf16(library))));
        } else {
            Fill(*r, fzmode::ModeCompiler::Compile(text));
        }
    } catch (const fzmode::ModeInternalError& e) {
        *r = fzmode_result();
        r->internal = true;
        r->errors.emplace_back("internal error: " + e.Type + ": " + e.Message, 0);
    } catch (const fzmode::ModeCompileException& e) {
        // (only a library that does not read gets here)
        *r = fzmode_result();
        r->internal = true;
        r->errors.emplace_back("internal error: ModeCompileException: line " + std::to_string(e.Line) + ": " + e.Message, 0);
    } catch (const std::bad_alloc&) {
        *r = fzmode_result();
        r->internal = true;
        r->errors.emplace_back("internal error: OutOfMemoryException: out of memory", 0);
    } catch (...) {
        *r = fzmode_result();
        r->internal = true;
        r->errors.emplace_back("internal error: Exception: unknown", 0);
    }
    return r;
}

extern "C" int fzmode_ok(const fzmode_result* r) { return r && r->ok ? 1 : 0; }
extern "C" const uint8_t* fzmode_package(const fzmode_result* r, size_t* length) {
    if (length) *length = r && r->ok ? r->package.size() : 0;
    return r && r->ok ? r->package.data() : nullptr;
}
extern "C" const char* fzmode_hash(const fzmode_result* r) { return r ? r->hash.c_str() : ""; }
extern "C" const char* fzmode_share_code(const fzmode_result* r) { return r ? r->share.c_str() : ""; }
extern "C" int64_t fzmode_budget(const fzmode_result* r) { return r ? r->budget : 0; }
extern "C" size_t fzmode_error_count(const fzmode_result* r) { return r ? r->errors.size() : 0; }
extern "C" size_t fzmode_warning_count(const fzmode_result* r) { return r ? r->warnings.size() : 0; }
static const char* Entry(const std::vector<std::pair<std::string, int>>& list, size_t i, int* line, int* column) {
    if (column) *column = 0;
    if (i >= list.size()) {
        if (line) *line = 0;
        return nullptr;
    }
    if (line) *line = list[i].second;
    return list[i].first.c_str();
}
extern "C" const char* fzmode_error(const fzmode_result* r, size_t i, int* line, int* column) {
    static const std::vector<std::pair<std::string, int>> none;
    return Entry(r ? r->errors : none, i, line, column);
}
extern "C" const char* fzmode_warning(const fzmode_result* r, size_t i, int* line, int* column) {
    static const std::vector<std::pair<std::string, int>> none;
    return Entry(r ? r->warnings : none, i, line, column);
}
extern "C" int fzmode_internal_error(const fzmode_result* r) { return r && r->internal ? 1 : 0; }
extern "C" void fzmode_free(fzmode_result* r) { delete r; }

extern "C" const char* fzmode_values_refusal(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues) {
    if (!r || !r->mode || nvalues < 0) return nullptr;
    try {
        auto why = fzmode::ValuesRefusal(*r->mode, *Values(values, nvalues));
        if (!why) return nullptr;
        r->text = *why;
        return r->text.c_str();
    } catch (const fzmode::ModeInternalError& e) {
        r->text = e.Type + ": " + e.Message;
        return r->text.c_str();
    } catch (...) {
        return nullptr;
    }
}

extern "C" const char* fzmode_start_json(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, const int32_t* teams,
                                         ptrdiff_t nteams) {
    if (!r || !r->mode) return nullptr;
    try {
        r->refusal.clear();
        r->start = fzmode::ToJson(fzmode::Start(*r->mode, Values(values, nvalues), Values(teams, nteams)));
        return r->start.c_str();
    } catch (const fzmode::ModeInternalError& e) {
        r->refusal = e.Type + ": " + e.Message;
    } catch (...) {
        r->refusal = "Exception: unknown";
    }
    return nullptr;
}

extern "C" const char* fzmode_terms_rules_json(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues) {
    if (!r || !r->mode) return nullptr;
    try {
        auto rules = fzmode::ModeTerms::Of(*r->mode, Values(values, nvalues)).Rules();
        std::string out = "{";
        for (size_t i = 0; i < rules.size(); i++) {
            // (the rules' names are lower-case words between dashes: nothing to escape)
            out += (i ? ",\"" : "\"") + rules[i].first + "\":" + std::to_string(rules[i].second);
        }
        r->rules = out + "}";
        return r->rules.c_str();
    } catch (...) {
        return nullptr;
    }
}

extern "C" const char* fzmode_terms_pack(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int* from_file) {
    if (from_file) *from_file = 0;
    if (!r || !r->mode) return nullptr;
    try {
        const fzmode::ModeTerms terms = fzmode::ModeTerms::Of(*r->mode, Values(values, nvalues));
        if (from_file) *from_file = terms.PackFromFile ? 1 : 0;
        r->pack = terms.Pack.value_or(std::string());
        return r->pack.c_str();
    } catch (...) {
        return nullptr;
    }
}

extern "C" int fzmode_terms_pack_param(fzmode_result* r) {
    if (!r || !r->mode) return -1;
    try {
        return fzmode::ModeTerms::Of(*r->mode).PackParam.value_or(-1);
    } catch (...) {
        return -1;
    }
}

extern "C" int fzmode_terms_pack_stated(fzmode_result* r) {
    if (!r || !r->mode) return 0;
    try {
        return fzmode::ModeTerms::Of(*r->mode).PackStated ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

extern "C" int fzmode_laps_for(fzmode_result* r, int course, const int32_t* values, ptrdiff_t nvalues) {
    if (!r || !r->mode) return -1;
    try {
        return fzmode::LapsFor(*r->mode, course, Values(values, nvalues)).value_or(-1);
    } catch (...) {
        return -1;
    }
}

extern "C" const char* fzmode_refusal(const fzmode_result* r) { return r ? r->refusal.c_str() : ""; }

extern "C" fzmode_result* fzmode_read(const uint8_t* package, size_t length) {
    fzmode_result* r = new (std::nothrow) fzmode_result();
    if (!r) return nullptr;
    try {
        std::vector<uint8_t> bytes(package, package + (package ? length : 0));
        auto mode = std::make_shared<fzmode::ModePackage>(fzmode::ReadPackage(bytes));
        r->package = mode->Write();
        r->hash = fzmode::ModePackage::Hash(r->package);
        r->share = fzmode::ModePackage::ShareCode(r->hash);
        r->mode = mode;
        r->ok = true;
    } catch (const fzmode::ModeInternalError& e) {
        *r = fzmode_result();
        r->errors.emplace_back(e.Type + ": " + e.Message, 0);
    } catch (const std::bad_alloc&) {
        *r = fzmode_result();
        r->internal = true;
        r->errors.emplace_back("internal error: OutOfMemoryException: out of memory", 0);
    } catch (...) {
        *r = fzmode_result();
        r->internal = true;
        r->errors.emplace_back("internal error: Exception: unknown", 0);
    }
    return r;
}

// ---- the mode as a page shows it (fzmode.h): reads of the compiled package and of ModeTerms ----
extern "C" const char* fzmode_name(const fzmode_result* r) { return r && r->mode ? r->mode->Name.c_str() : ""; }
extern "C" const char* fzmode_about(const fzmode_result* r) { return r && r->mode ? r->mode->About.c_str() : ""; }
extern "C" const char* fzmode_badge(const fzmode_result* r) { return r && r->mode ? r->mode->Badge.c_str() : ""; }
extern "C" size_t fzmode_param_count(const fzmode_result* r) { return r && r->mode ? r->mode->Params.size() : 0; }
extern "C" int fzmode_param(const fzmode_result* r, size_t i, fzmode_param_info* out) {
    if (!r || !r->mode || i >= r->mode->Params.size() || !out) return 0;
    const fzmode::ModeParam& p = r->mode->Params[i];
    out->name = p.Name.c_str(), out->label = p.Label.c_str();
    out->or_word = p.Or ? p.Or->c_str() : "";
    out->unit = p.Unit.c_str();
    out->kind = int(p.Kind), out->real = p.Type == fzmode::ModeType::Real ? 1 : 0;
    out->least = p.Least, out->most = p.Most, out->top = p.Top(), out->step = p.Step, out->value_default = p.Default;
    out->choices = int(p.Choices.size());
    return 1;
}
extern "C" const char* fzmode_param_choice(const fzmode_result* r, size_t i, int choice) {
    if (!r || !r->mode || i >= r->mode->Params.size()) return nullptr;
    const fzmode::ModeParam& p = r->mode->Params[i];
    return choice >= 0 && size_t(choice) < p.Choices.size() ? p.Choices[size_t(choice)].c_str() : nullptr;
}
extern "C" int fzmode_terms_courses(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* out, int max) {
    if (!r || !r->mode) return 0;
    try {
        const fzmode::ModeTerms t = fzmode::ModeTerms::Of(*r->mode, Values(values, nvalues));
        std::vector<int> list;
        if (t.Course) list.push_back(*t.Course);
        else if (t.Courses) list = *t.Courses;
        int n = 0;
        for (int c : list)
            if (n < max && out) out[n++] = c;
        return n;
    } catch (...) {
        return 0;
    }
}
extern "C" int fzmode_terms_machines(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* out, int max, int* customs_off) {
    if (customs_off) *customs_off = 0;
    if (!r || !r->mode) return -1;
    try {
        const fzmode::ModeTerms t = fzmode::ModeTerms::Of(*r->mode, Values(values, nvalues));
        if (customs_off) *customs_off = t.CustomsOff ? 1 : 0;
        if (!t.Machines) return -1;
        int n = 0;
        for (int m : *t.Machines)
            if (n < max && out) out[n++] = m;
        return n;
    } catch (...) {
        return -1;
    }
}

extern "C" const char* fzmode_source(const fzmode_result* r, size_t* units) {
    if (units) *units = r ? r->sourceUnits : 0;
    return r ? r->source.c_str() : "";
}
extern "C" int fzmode_param_type(const fzmode_result* r, size_t i) {
    return r && r->mode && i < r->mode->Params.size() ? int(r->mode->Params[i].Type) : -1;
}
extern "C" const char* fzmode_param_rule(const fzmode_result* r, size_t i) {
    return r && r->mode && i < r->mode->Params.size() ? r->mode->Params[i].Rule.c_str() : nullptr;
}
extern "C" int fzmode_terms_racers(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* least, int32_t* most) {
    if (!r || !r->mode) return 0;
    try {
        const fzmode::ModeTerms t = fzmode::ModeTerms::Of(*r->mode, Values(values, nvalues));
        if (!t.Racers) return 0;
        if (least) *least = t.Racers->Least;
        if (most) *most = t.Racers->Most;
        return 1;
    } catch (...) {
        return 0;
    }
}
extern "C" int fzmode_terms_course_list(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* out, int max) {
    if (!r || !r->mode) return -1;
    try {
        const fzmode::ModeTerms t = fzmode::ModeTerms::Of(*r->mode, Values(values, nvalues));
        if (!t.Courses) return -1;
        int n = 0;
        for (int c : *t.Courses)
            if (n < max && out) out[n++] = c;
        return n;
    } catch (...) {
        return -1;
    }
}

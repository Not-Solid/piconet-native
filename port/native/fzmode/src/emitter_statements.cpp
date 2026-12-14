// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// ModeEmitter.Statements.cs: statements, actions and their texts, waits and subs.
#include "emitter_internal.h"

namespace fzmode {

using namespace EmitterTables;

// The parts hud_move places that show and hide refuse, with why: the game draws each as it does (0.6.5).
static const std::vector<std::pair<std::string, std::string>> PlacedOnly = {
    {"SPARE", "the spare-machine counter is shown and hidden by show_number"},
    {"SKULLS", "the KO skulls are shown as the game shows them"},
    {"WRONG_WAY", "the wrong-way sign is raised by the race and stock_banner"},
    {"BANNERS", "the banners are raised by the race and stock_banner"},
    {"FINISH", "FINISH and RETIRED are the race's own"},
    {"CHECK", "the CHECK sign is the game's own; hud clean takes it off"},
    {"SCORE", "the score counter is shown and hidden by show_score"},
    {"TEXT", "the text is shown and hidden by show_text"},
};

const std::vector<std::string> ModeEmitter::MapSymbols = {"CROWN"};

void ModeEmitter::Statements(const std::vector<StmtP>& statements) {
    int mark = int(_locals.size());
    for (auto& statement : statements) Statement(*statement);
    Free(mark);
}

void ModeEmitter::Statement(const ModeStatement& statement) {
    In(statement.Line);
    _line = statement.Line;
    if (auto local = As<ModeLocal>(&statement)) LocalStatement(*local);
    else if (auto assign = As<ModeAssign>(&statement)) Assign(*assign);
    else if (auto branch = As<ModeIf>(&statement)) If(*branch);
    else if (auto loop = As<ModeForEach>(&statement)) {
        if (loop->Keys.empty()) Seats(loop->Line, loop->Bound, loop->Where.get(), [&](const Local&) { Statements(loop->Body); }, false, loop->Set.get());
        else Sorted(*loop);
    } else if (auto repeat = As<ModeRepeat>(&statement)) Repeat(*repeat);
    else if (auto action = As<ModeActionStatement>(&statement)) Act(*action);
    else if (auto wait = As<ModeWait>(&statement)) Wait(*wait);
    else if (auto call = As<ModeCallStatement>(&statement)) {
        auto found = names.Find(call->Call->Function);
        if (!found || found->Kind != ModeNameKind::Sub) {
            throw ModeCompileException(call->Line, "'" + call->Call->Function + "' is not a sub: call takes a sub");
        }
        Inline(*call->Call, true);
    } else if (auto back = As<ModeReturn>(&statement)) Return(*back);
    else throw ModeCompileException(statement.Line, "this statement is not of api 1");
    _nesting--;
}

void ModeEmitter::LocalStatement(const ModeLocal& local) {
    if (!local.Value) Zero(local.Type);
    else Value(*local.Value, local.Type, "the " + ModeTypeWord(local.Type) + " " + local.Name);
    StoreTo(Declare(local.Line, local.Name, local.Type));
}

void ModeEmitter::Zero(ModeType type) {
    for (int k = 0; k < Width(type); k++) Push(type == ModeType::Seat ? -1 : 0);
}

std::string ModeEmitter::ModeTypeWord(ModeType type) { return ModeTypes::Name(type).substr(type == ModeType::Int ? 3 : 2); }

void ModeEmitter::Assign(const ModeAssign& assign) {
    if (auto name = As<ModeName>(assign.Target)) {
        if (auto local = FindLocal(name->Name)) {
            if (local->Fixed) {
                throw ModeCompileException(assign.Line, "'" + name->Name + "' is the seat the rule or loop is on: it cannot be assigned");
            }
            auto l = *local;
            Work(assign, l.Type, "the " + ModeTypeWord(l.Type) + " " + name->Name, [&] { LoadFrom(l); });
            StoreTo(l);
            return;
        }
        auto found = names.Find(name->Name);
        if (found && found->Kind == ModeNameKind::Global) {
            int index = found->Index;
            Work(assign, found->Type, "the " + ModeTypeWord(found->Type) + " " + name->Name, [&] { Op(ModeOp::LoadGlobal, {index}); });
            Op(ModeOp::StoreGlobal, {index});
            return;
        }
        std::string message;
        if (!found) message = "'" + name->Name + "' is not declared";
        else if (found->Kind == ModeNameKind::Const) message = "'" + name->Name + "' is a constant: it cannot be assigned";
        else if (found->Kind == ModeNameKind::Param) message = "'" + name->Name + "' is a parameter: the lobby sets it, a rule cannot";
        else if (found->Kind == ModeNameKind::SeatVariable)
            message = "'" + name->Name + "' is kept per seat: write seat." + name->Name + " or s." + name->Name;
        else if (found->Kind == ModeNameKind::TeamVariable)
            message = "'" + name->Name + "' is kept per team: write seat.team." + name->Name + " or s.team." + name->Name;
        else if (found->Kind == ModeNameKind::Sub) message = "'" + name->Name + "' is a sub: it cannot be assigned";
        else message = "'" + name->Name + "' is not declared";
        throw ModeCompileException(assign.Line, message);
    }
    if (auto field = As<ModeField>(assign.Target)) {
        AssignField(assign, *field);
        return;
    }
    throw ModeCompileException(assign.Line, "only a variable or a seat's field can be assigned");
}

void ModeEmitter::Work(const ModeAssign& assign, ModeType type, const std::string& what, const std::function<void()>& load) {
    if (assign.Operator == "=") {
        Value(*assign.Value, type, what);
        return;
    }
    if (type == ModeType::Seats && (assign.Operator == "+=" || assign.Operator == "-=")) {
        load();
        Value(*assign.Value, ModeType::Seats, what);
        Op(assign.Operator == "+=" ? ModeOp::BitOr : ModeOp::BitAndNot);
        return;
    }
    if (!ModeTypes::IsNumber(type)) {
        throw ModeCompileException(assign.Line, "'" + assign.Operator + "' works numbers, and " + what + " is " + ModeTypes::Name(type));
    }
    load();
    Value(*assign.Value, type, what);
    std::string first = assign.Operator.substr(0, 1);
    auto& o = BinaryOp(first);
    Op(type == ModeType::Real ? *o.RealOp : *o.IntOp);
}

void ModeEmitter::AssignField(const ModeAssign& assign, const ModeField& field) {
    if (IsRace(*field.Target)) {
        auto live = Action("race." + field.Field);
        if (!live) throw ModeCompileException(assign.Line, "race." + field.Field + " is the game's to say: it cannot be assigned");
        auto liveRead = RaceRead(field.Field);
        if (!liveRead) throw NoMatch();
        Work(assign, At(live->Args, 0), "race." + field.Field, [&] { Op(ModeOp::RaceRead, {int64_t(liveRead->Id)}); });
        Used.emplace(live->Id, assign.Line);
        Op(ModeOp::Action, {int64_t(live->Id)});
        return;
    }
    auto inner = As<ModeField>(field.Target);
    if (inner && inner->Field == "team") {
        if (auto kept = names.Variable(field.Field, ModeNameKind::TeamVariable)) {
            int index = kept->Index;
            Value(*inner->Target, ModeType::Seat, "'.team." + field.Field + "'");
            Work(assign, kept->Type, "the " + ModeTypeWord(kept->Type) + " " + field.Field, [&] {
                Emit(*inner->Target);
                Op(ModeOp::LoadTeamVar, {index});
            });
            Op(ModeOp::StoreTeamVar, {index});
            return;
        }
    }
    if (inner && inner->Field == "base") {
        auto own = As<ModeField>(inner->Target);
        if (own && own->Field == "stat") {
            throw ModeCompileException(assign.Line, "seat.stat.base." + field.Field + " is the machine's own: write seat.stat." + field.Field);
        }
    }
    if (inner && inner->Field == "stat") {
        auto word = Action("seat.stat." + field.Field);
        if (!word) throw ModeCompileException(assign.Line, "a seat has no stat '" + field.Field + "': " + StatNames());
        auto current = SeatRead("stat." + field.Field);
        if (!current) throw NoMatch();
        Value(*inner->Target, ModeType::Seat, "'.stat." + field.Field + "'");
        Work(assign, At(word->Args, 1), "seat.stat." + field.Field, [&] {
            Emit(*inner->Target);
            Op(ModeOp::SeatRead, {int64_t(current->Id)});
        });
        Used.emplace(word->Id, assign.Line);
        Written("stat." + field.Field, assign);
        Op(ModeOp::Action, {int64_t(word->Id)});
        return;
    }
    auto action = Action("seat." + field.Field);
    auto read = SeatRead(field.Field);
    Value(*field.Target, ModeType::Seat, "'." + field.Field + "'");
    if (action) {
        auto choice = ModeWords::ActionChoices.find({action->Id, 1});
        if (choice != ModeWords::ActionChoices.end()) {
            if (assign.Operator != "=") {
                throw ModeCompileException(assign.Line, "seat." + field.Field + " takes a name: write seat." + field.Field + " = " +
                                                            At(Choices(choice->second), 0) + ";");
            }
            Choice(*assign.Value, choice->second, "seat." + field.Field);
            Op(ModeOp::Action, {int64_t(action->Id)});
            return;
        }
    }
    if (action) {
        Written(field.Field, assign);
        // (a seat action with no read of its name reads the C#'s default, id 0)
        int64_t readId = read ? int64_t(read->Id) : 0;
        Work(assign, At(action->Args, 1), "seat." + field.Field, [&] {
            Emit(*field.Target);
            Op(ModeOp::SeatRead, {readId});
        });
        Op(ModeOp::Action, {int64_t(action->Id)});
        return;
    }
    if (auto variable = names.Find(field.Field); variable && variable->Kind == ModeNameKind::SeatVariable) {
        int index = variable->Index;
        Work(assign, variable->Type, "the " + ModeTypeWord(variable->Type) + " " + field.Field, [&] {
            Emit(*field.Target);
            Op(ModeOp::LoadSeatVar, {index});
        });
        Op(ModeOp::StoreSeatVar, {index});
        return;
    }
    throw ModeCompileException(assign.Line, read ? "seat." + field.Field + " is the game's to say: it cannot be assigned"
                                                 : "a seat has no '" + field.Field + "' (neither a word of api " + ModeWords::ApiVersion +
                                                       " nor a seat variable)");
}

void ModeEmitter::If(const ModeIf& branch) {
    Value(*branch.Condition, ModeType::Bool, "if");
    int otherwise = JumpAhead(ModeOp::JumpIfZero);
    Statements(branch.Then);
    if (!branch.Else) {
        Land(otherwise);
        return;
    }
    int end = JumpAhead(ModeOp::Jump);
    Land(otherwise);
    Statements(*branch.Else);
    Land(end);
}

void ModeEmitter::Sorted(const ModeForEach& loop) {
    if (_sorts >= ModeWords::Sorts) {
        throw ModeCompileException(loop.Line, "sorted loops (for each ... by) nest at most " + Str(ModeWords::Sorts) + " deep");
    }
    if (loop.Keys.size() > 8) throw ModeCompileException(loop.Line, "a sorted loop takes at most 8 keys");
    int buffer = _sorts;
    int descending = 0, reals = 0;
    _sorts++;  // (a key's own sorted helper takes the next buffer)
    Op(ModeOp::SortBegin, {buffer});
    Seats(
        loop.Line, loop.Bound, loop.Where.get(),
        [&](const Local& seat) {
            for (size_t k = 0; k < loop.Keys.size(); k++) {
                reals |= Key(*loop.Keys[k].Key) == ModeType::Real ? 1 << k : 0;
                descending |= loop.Keys[k].Descending ? 1 << k : 0;
            }
            Op(ModeOp::LoadLocal, {seat.Slot});
            Op(ModeOp::SortAdd, {buffer, int64_t(loop.Keys.size())});
        },
        true, loop.Set.get());
    Op(ModeOp::SortRun, {buffer, int64_t(loop.Keys.size()), descending, reals});
    int mark = int(_locals.size());
    auto walked = Bind(loop.Line, loop.Bound);
    _seatLoops++;
    Loop(
        ModeWords::Seats,
        [&]() -> std::vector<int> {
            Op(ModeOp::SortNext, {buffer});
            Op(ModeOp::Dup);
            Push(-1);
            Op(ModeOp::IEq);
            return {JumpAhead(ModeOp::JumpIfNotZero)};
        },
        [&]() {
            Op(ModeOp::StoreLocal, {walked.Slot});
            Statements(loop.Body);
        });
    Op(ModeOp::Pop);
    _seatLoops--;
    _sorts--;
    Free(mark);
}

void ModeEmitter::Repeat(const ModeRepeat& repeat) {
    int64_t times;
    auto folded = names.Fold(*repeat.Count);
    if (folded && folded->Type == ModeType::Int) {
        Push(folded->Cell);
        times = std::max(0, folded->Cell);
    } else {
        auto name = As<ModeName>(repeat.Count);
        auto param = name ? names.Find(name->Name) : nullptr;
        if (param && param->Kind == ModeNameKind::Param && param->Type == ModeType::Int && param->Param && !param->Param->Or) {
            Op(ModeOp::Param, {param->Index});
            times = std::max(0, param->Param->Most);
        } else {
            throw ModeCompileException(repeat.Line, "repeat takes a whole-number constant or parameter");
        }
    }
    int mark = int(_locals.size());
    auto counter = Temporary(repeat.Line, ModeType::Int);
    Op(ModeOp::StoreLocal, {counter.Slot});
    Loop(
        times,
        [&]() -> std::vector<int> {
            Op(ModeOp::LoadLocal, {counter.Slot});
            Push(0);
            Op(ModeOp::IGt);
            return {JumpAhead(ModeOp::JumpIfZero)};
        },
        [&]() {
            Statements(repeat.Body);
            Op(ModeOp::LoadLocal, {counter.Slot});
            Push(1);
            Op(ModeOp::ISub);
            Op(ModeOp::StoreLocal, {counter.Slot});
        });
    Free(mark);
}

void ModeEmitter::Act(const ModeActionStatement& statement) {
    auto action = Action(statement.Action);
    if (!action) throw NoMatch();
    std::vector<ExprP> arguments = statement.Arguments;
    // show_score's (and show_time's) label and font are optional, as show_text's font is: a trailing argument left out is
    // a blank literal, which the loop below pushes as 0
    if (action->Id == ModeAction::ShowScore || action->Id == ModeAction::ShowTime || action->Id == ModeAction::ShowText) {
        while (arguments.size() >= 2 && arguments.size() < action->Args.size()) {
            auto blank = std::make_shared<ModeLiteral>(statement.Line, ModeType::Int, 0, "");
            _made.push_back(blank);
            arguments.push_back(blank);
        }
    }
    if (arguments.size() != action->Args.size()) {
        throw ModeCompileException(statement.Line, action->Name + " takes " + Str(int64_t(action->Args.size())) + " argument" +
                                                       (action->Args.size() == 1 ? "" : "s") + ", not " + Str(int64_t(arguments.size())));
    }
    bool scoreOrText = action->Id == ModeAction::ShowScore || action->Id == ModeAction::ShowTime || action->Id == ModeAction::ShowText;
    for (size_t i = 0; i < arguments.size(); i++) {
        auto& argument = arguments[i];
        auto literal = As<ModeLiteral>(argument);
        if (literal && literal->Type == ModeType::Seat && literal->Bits == -1) {
            warnings.push_back(Message(statement.Line, action->Name + " on none does nothing"));
        }
        if (scoreOrText && literal && literal->Text.empty() && literal->Type == ModeType::Int && i >= 2) {
            Push(0);  // (the font left out: the first, BLOCK)
            continue;
        }
        auto choice = ModeWords::ActionChoices.find({action->Id, int(i)});
        if (choice != ModeWords::ActionChoices.end()) {
            if (action->Id == ModeAction::Show || action->Id == ModeAction::Hide) {
                if (auto part = As<ModeName>(argument)) {
                    for (auto& [placed, why] : PlacedOnly)
                        if (placed == part->Name)
                            throw ModeCompileException(statement.Line, action->Name + " " + part->Name + ": " + why + " (hud_move places it)");
                }
            }
            Choice(*argument, choice->second, action->Name);
            continue;
        }
        if ((action->Id == ModeAction::Tag && i == 1) || ((action->Id == ModeAction::ShowScore || action->Id == ModeAction::ShowTime) && i == 2) ||
            (action->Id == ModeAction::ShowText && i == 1)) {
            Push(literal && literal->Text.empty() ? 0 : TagText(*argument, action->Name));
            continue;
        }
        if (action->Id == ModeAction::MapChar && i == 1) {
            Push(MapChar(*argument));
            continue;
        }
        if (action->Id == ModeAction::Say) {
            Push(SayText(*argument));
            continue;
        }
        Value(*argument, action->Args[i], action->Name);
    }
    Op(ModeOp::Action, {int64_t(action->Id)});
    Used.emplace(action->Id, statement.Line);
}

static std::string ReplaceAll(const std::string& s, const std::string& from, const std::string& to) {
    std::string out;
    size_t at = 0;
    for (;;) {
        size_t next = s.find(from, at);
        if (next == std::string::npos) break;
        out += s.substr(at, next - at) + to;
        at = next + from.size();
    }
    return out + s.substr(at);
}

int ModeEmitter::TagText(const ModeExpr& expr, const std::string& word) {
    auto text = As<ModeTagText>(&expr);
    if (!text) {
        throw ModeCompileException(expr.Line, word == "tag"         ? "tag takes its text in quotes: tag s, \"BOMB\";"
                                              : word == "show_text" ? "show_text takes its text in quotes: show_text s, \"GO\";"
                                              : word == "show_time" ? "show_time takes its label in quotes: show_time s, n, \"BEST\";"
                                                                    : "show_score takes its label in quotes: show_score s, n, \"KOS\";");
    }
    if (auto refused = ModeTagTexts::Refusal(text->Text)) {
        throw ModeCompileException(text->Line, word == "tag" ? *refused : ReplaceAll(*refused, "tag", word));
    }
    // tag's settings (0.6.5): a text with other settings is another text; show_score and show_text take the text
    // whatever its settings
    auto look = word == "tag" ? TagLook(*text) : ModeTagLooks::Default;
    int known = -1;
    for (size_t i = 0; i < TagTexts.size() && (word != "tag" || i < TagLooks.size()); i++) {
        if (TagTexts[i] == text->Text && (word != "tag" || TagLooks[i] == look)) {
            known = int(i);
            break;
        }
    }
    if (known >= 0) return known + 1;
    if (int(TagTexts.size()) == ModeWords::TagTexts) {
        bool other = false;
        for (auto& l : TagLooks)
            if (l != ModeTagLooks::Default) other = true;
        throw ModeCompileException(text->Line, word + ": a mode uses at most " + Str(ModeWords::TagTexts) +
                                                   " different texts (tag's, show_score's and show_text's together" +
                                                   (other ? ", a text with other settings another" : "") + "): \"" + text->Text + "\" is one more");
    }
    TagTexts.push_back(text->Text);
    TagLooks.push_back(look);
    return int(TagTexts.size());
}

ModeTagLookValues ModeEmitter::TagLook(const ModeTagText& text) {
    ModeTagLook written = text.Look ? *text.Look : ModeTagLook{};
    bool none = !written.SizeMin && !written.SizeMax && !written.Range;
    if (!none) {
        auto since = ModeWords::SetupsSince.find(ModeSetup::TagLooks);
        if (since == ModeWords::SetupsSince.end()) throw NoKey("TagLooks");
        if (Api < since->second) {
            throw ModeCompileException(text.Line, "tag's size and range need api " + ModeLevels::Version(since->second) +
                                                      ": this file says api " + ModeLevels::Version(Api));
        }
    }
    ModeTagLookValues look{written.Range ? *written.Range : ModeTagLooks::DefaultRange,
                           written.SizeMin ? *written.SizeMin : ModeTagLooks::DefaultSizeMin,
                           written.SizeMax ? *written.SizeMax : ModeTagLooks::DefaultSizeMax};
    if (auto refused = ModeTagLooks::Refusal(look)) throw ModeCompileException(text.Line, *refused);
    return look;
}

// The runes of a UTF-8 text (valid UTF-8, as the C++ strings are): the code points.
static std::vector<uint32_t> Runes(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        uint8_t b = uint8_t(s[i]);
        int len = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
        uint32_t cp = len == 1 ? b : len == 2 ? (b & 0x1Fu) : len == 3 ? (b & 0x0Fu) : (b & 0x07u);
        for (int k = 1; k < len && i + size_t(k) < s.size(); k++) cp = cp << 6 | (uint8_t(s[i + size_t(k)]) & 0x3Fu);
        out.push_back(cp);
        i += size_t(len);
    }
    return out;
}
// Rune.IsControl (Cc) and Rune.IsWhiteSpace (.NET's list)
static bool IsControlRune(uint32_t c) { return c <= 0x1F || (c >= 0x7F && c <= 0x9F); }
static bool IsWhiteRune(uint32_t c) {
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
           c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

int ModeEmitter::MapChar(const ModeExpr& expr) {
    if (auto name = As<ModeName>(&expr); name && !FindLocal(name->Name)) {
        for (size_t shape = 0; shape < MapSymbols.size(); shape++)
            if (MapSymbols[shape] == name->Name) return MapShapes + int(shape);
    }
    auto text = As<ModeTagText>(&expr);
    auto runes = text ? Runes(text->Text) : std::vector<uint32_t>();
    if (runes.size() != 1 || IsControlRune(runes[0]) || IsWhiteRune(runes[0])) {
        throw ModeCompileException(expr.Line, "map_char takes one character in quotes, as map_char s, \"K\"; or map_char s, \"\xE2\x99\x9B\";, or a shape: " +
                                                  Join(", ", MapSymbols));
    }
    return int(runes[0]);
}

int ModeEmitter::SayText(const ModeExpr& expr) {
    auto text = As<ModeTagText>(&expr);
    if (!text) throw ModeCompileException(expr.Line, "say takes its text in quotes: say \"Hold A to accelerate.\";");
    if (auto refused = ModeSayTexts::Refusal(text->Text)) throw ModeCompileException(text->Line, *refused);
    for (size_t i = 0; i < SayTexts.size(); i++)
        if (SayTexts[i] == text->Text) return int(i) + 1;
    if (int(SayTexts.size()) == ModeWords::SayTexts) {
        throw ModeCompileException(text->Line, "say: a mode uses at most " + Str(ModeWords::SayTexts) + " different texts: \"" + text->Text +
                                                   "\" is one more");
    }
    SayTexts.push_back(text->Text);
    return int(SayTexts.size());
}

void ModeEmitter::Choice(const ModeExpr& expr, const std::string& choice, const std::string& what) {
    auto& values = Choices(choice);
    int index = -1;
    if (auto name = As<ModeName>(&expr); name && !FindLocal(name->Name)) {
        for (size_t i = 0; i < values.size(); i++)
            if (values[i] == name->Name) {
                index = int(i);
                break;
            }
    }
    if (index < 0) throw ModeCompileException(expr.Line, what + " takes one of " + Join(", ", values));
    auto since = ModeWords::ChoiceValuesSince.find({choice, index});
    if (since != ModeWords::ChoiceValuesSince.end() && since->second > Api) {
        throw ModeCompileException(expr.Line, what + " " + values[size_t(index)] + " needs api " + ModeLevels::Version(since->second) +
                                                  ": this file says api " + ModeLevels::Version(Api));
    }
    Push(index);
}

// ---- Waits and subs ----

void ModeEmitter::Wait(const ModeWait& wait) {
    if (_gameStart) {
        throw ModeCompileException(wait.Line, "a wait counts steps, and game_start comes before the first one: use countdown or race_start");
    }
    if (_noWait > 0) {
        throw ModeCompileException(wait.Line, "a wait stands in a rule's body (or a sub called with call), not in a sub called inside an expression or a condition");
    }
    if (_sorts > 0) {
        throw ModeCompileException(wait.Line, "a rule cannot wait inside a sorted loop (for each ... by): the order is the step's");
    }
    if (Slots() > ModeWords::WaitLocals) {
        throw ModeCompileException(wait.Line, "a waiting rule keeps at most " + Str(ModeWords::WaitLocals) +
                                                  " locals (its event's seat, the loops' and a vec's three included): here it would keep " + Str(Slots()));
    }
    uint32_t condition = ModeRule::None;
    if (wait.Condition) {
        int over = JumpAhead(ModeOp::Jump);
        condition = Here();
        _noWait++;
        Value(*wait.Condition, ModeType::Bool, wait.Kind + " when");
        _noWait--;
        Op(ModeOp::Ret);
        Land(over);
    }
    Value(*wait.Steps, ModeType::Int, "wait");
    Op(ModeOp::Wait, {Slots(), wait.Kind == "abort" ? 1 : wait.Kind == "restart" ? 2 : 0, int64_t(condition)});
    _waits = true;
}

std::optional<ModeType> ModeEmitter::Inline(const ModeCall& call, bool statement) {
    auto found = names.Find(call.Function);
    if (!found || !found->Sub) throw ModeInternalError("NullReferenceException", "Object reference not set to an instance of an object.");
    SubP sub = found->Sub;
    for (auto& s : _subs)
        if (s.Name == sub->Name) {
            throw ModeCompileException(call.Line, "the sub " + sub->Name + " calls itself: a sub may not, directly or through another");
        }
    if (call.Arguments.size() != sub->Params.size()) {
        throw ModeCompileException(call.Line, sub->Name + " takes " + Str(int64_t(sub->Params.size())) + " argument" +
                                                  (sub->Params.size() == 1 ? "" : "s") + ", not " + Str(int64_t(call.Arguments.size())));
    }
    if (!statement && !sub->Returns) {
        throw ModeCompileException(call.Line, "the sub " + sub->Name + " gives no value: call it as a statement, call " + sub->Name + "(...);");
    }
    int mark = int(_locals.size());
    for (size_t i = 0; i < sub->Params.size(); i++) {
        Value(*call.Arguments[i], sub->Params[i].Type, sub->Name + "'s " + sub->Params[i].Name);
    }
    int scope = _scope;
    auto seen = _implicit;
    _scope = int(_locals.size());
    _implicit.clear();
    std::vector<Local> parameters;
    for (auto& p : sub->Params) parameters.push_back(Declare(call.Line, p.Name, p.Type));
    for (size_t i = parameters.size(); i > 0; i--) StoreTo(parameters[i - 1]);
    std::optional<Local> value;
    if (sub->Returns) {
        Zero(*sub->Returns);
        value = Spill(call.Line, *sub->Returns);
    }
    _subs.push_back(Sub_{sub->Name, sub->Returns, value, {}});
    _noWait += statement ? 0 : 1;
    Statements(sub->Body);
    _noWait -= statement ? 0 : 1;
    auto jumps = std::move(_subs.back().Jumps);
    _subs.pop_back();
    for (int jump : jumps) Land(jump);
    _scope = scope;
    _implicit.insert(_implicit.end(), seen.begin(), seen.end());
    if (!statement && value) LoadFrom(*value);
    Free(mark);
    return sub->Returns;
}

void ModeEmitter::Return(const ModeReturn& back) {
    if (_subs.empty()) throw ModeCompileException(back.Line, "return is a sub's: a rule's body ends at its end");
    size_t at = _subs.size() - 1;
    std::string name = _subs[at].Name;
    auto type = _subs[at].Type;
    auto value = _subs[at].Value;
    if (back.Value) {
        if (!type) throw ModeCompileException(back.Line, "the sub " + name + " gives no value: return;");
        Value(*back.Value, *type, name + "'s return");
        StoreTo(*value);
    } else if (type) {
        throw ModeCompileException(back.Line, "the sub " + name + " gives " + ModeTypes::Name(*type) + ": return it");
    }
    int jump = JumpAhead(ModeOp::Jump);
    _subs[at].Jumps.push_back(jump);
}

}  // namespace fzmode

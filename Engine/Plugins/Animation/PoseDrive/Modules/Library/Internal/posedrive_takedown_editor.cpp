// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_takedown_editor.h"

#include "posedrive_editor_io.h"
#include "posedrive_library_clips.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <type_traits>
#include <utility>

namespace AE::PoseDrive {

namespace {

[[nodiscard]] std::string Trim(std::string_view text) {
    std::size_t begin = 0U;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1U])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

[[nodiscard]] bool ParseNumber(std::string_view text, double& out) {
    const std::string trimmed = Trim(text);
    if (trimmed.empty()) {
        return false;
    }
    char* end = nullptr;
    const double value = std::strtod(trimmed.c_str(), &end);
    if (end != trimmed.c_str() + trimmed.size() || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

[[nodiscard]] bool ParseFloat(std::string_view text, float& out) {
    double value = 0.0;
    if (!ParseNumber(text, value)) {
        return false;
    }
    out = static_cast<float>(value);
    return true;
}

[[nodiscard]] std::string FormatNumber(const double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", value);
    return buffer;
}

[[nodiscard]] ae::Widget Dim(const std::string& text, const std::string& font = "small") {
    ae::Widget label = ae::Label(text);
    label.Font(font).Color("dim");
    return label;
}

[[nodiscard]] ae::Widget Heading(const std::string& text) {
    ae::Widget label = ae::Label(text);
    label.Font("semibold");
    return label;
}

[[nodiscard]] ae::Slot Centre() {
    return ae::Slot::Aligned(AE_ALIGN_START, AE_ALIGN_CENTER);
}

[[nodiscard]] ae::Widget Row(const std::string& name, const ae::Widget& widget, const std::string& tooltip = {}) {
    ae::Widget row = ae::HBox(8.0);
    ae::Widget label = ae::Label(name);
    label.FixedWidth(110.0).Color("dim");
    if (!tooltip.empty()) {
        label.Tooltip(tooltip);
    }
    row.Add(label, Centre());
    row.Add(widget, ae::Slot::Fill().Stretch(1.0F));
    return row;
}

/// A weak reference to `self`: a callback made with it does nothing once the editor is gone.
template <class F>
[[nodiscard]] auto Guard(const std::weak_ptr<TakedownEditor>& weak, F fn) {
    return [weak, fn = std::move(fn)](auto&&... args) {
        using Result = std::invoke_result_t<const F&, TakedownEditor&, decltype(args)&...>;
        if (const std::shared_ptr<TakedownEditor> self = weak.lock()) {
            return fn(*self, args...);
        }
        if constexpr (!std::is_void_v<Result>) {
            return Result{};
        }
    };
}

/// "partner.distance 0 .. 2.5", "partner.distance up to 2", "env.slope from 10".
[[nodiscard]] std::string DescribeCondition(const TraversalCondition& condition) {
    if (condition.hasMin && condition.hasMax) {
        return condition.name + " " + FormatNumber(condition.min) + " .. " + FormatNumber(condition.max);
    }
    if (condition.hasMin) {
        return condition.name + " from " + FormatNumber(condition.min);
    }
    if (condition.hasMax) {
        return condition.name + " up to " + FormatNumber(condition.max);
    }
    return condition.name;
}

[[nodiscard]] std::string DescribeHandoff(const Handoff& handoff) {
    switch (handoff.kind) {
    case HandoffKind::Release:
        return "release";
    case HandoffKind::Ragdoll:
        return "ragdoll (" + FormatNumber(handoff.impulse.x) + ", " + FormatNumber(handoff.impulse.y) + ", " + FormatNumber(handoff.impulse.z) + ")";
    case HandoffKind::Clip:
        return "clip " + handoff.clip;
    }
    return {};
}

[[nodiscard]] std::string DescribeSide(const AnchorSide side) {
    switch (side) {
    case AnchorSide::Between:
        return "between";
    case AnchorSide::Attacker:
        return "on the attacker";
    case AnchorSide::Victim:
        return "on the victim";
    }
    return {};
}

[[nodiscard]] const char* WhoName(const TakedownWho who) {
    return who == TakedownWho::Attacker ? "attacker" : "victim";
}

[[nodiscard]] const TakedownRow* RowAt(const TakedownSet& set, const int row) {
    return row >= 0 && row < static_cast<int>(set.rows.size()) ? &set.rows[static_cast<std::size_t>(row)] : nullptr;
}

} // namespace

TakedownEditor::TakedownEditor(std::string path) : m_path(std::move(path)), m_document(MakeEditorIo()) {}

TakedownEditor::~TakedownEditor() = default;

bool TakedownEditor::Start() {
    const DocumentResult result = m_document.Open(PathFromUtf8(m_path));
    if (!result.IsOk()) {
        m_error = result.message;
        return false;
    }
    m_libraries = ProjectLibraries();
    // The test starts with the characters one metre apart and facing each other.
    m_victim.position = Math::Vector3{0.0F, 0.0F, 1.0F};
    m_victim.yaw = 3.14159265F;
    return true;
}

// ------------------------------------------------------------------------------------------------ widgets

ae::Widget TakedownEditor::Toolbar() {
    return BuildToolbar();
}

ae::Widget TakedownEditor::Body(const bool toolbar) {
    ae::Widget window = ae::VBox();
    if (toolbar) {
        ae::Widget bar = ae::Panel();
        bar.Add(BuildToolbar());
        window.Add(bar);
    }
    ae::Widget bottom = ae::SplitH();
    bottom.Add(ae::Panel().Add(ae::Scroll().Add(BuildTestPane())), ae::Slot::Pane(0.0F, 340.0F).Stretch(1.0F));
    bottom.Add(ae::Panel().Add(BuildProblemsPane()), ae::Slot::Pane(0.0F, 300.0F).Stretch(1.0F));
    ae::Widget body = ae::SplitV();
    body.Add(ae::Panel().Add(BuildRowsPane()), ae::Slot::Pane(0.0F, 220.0F).Stretch(1.0F));
    body.Add(bottom, ae::Slot::Pane(270.0F, 150.0F));
    window.Add(body, ae::Slot::Fill());

    m_status = Dim("");
    ae::Widget footer = ae::HBox(8.0);
    footer.Add(m_status, ae::Slot::Aligned(AE_ALIGN_FILL, AE_ALIGN_CENTER).Stretch(1.0F).Margin(8.0F, 2.0F, 8.0F, 2.0F));
    window.Add(footer);
    m_shownRevision = 0U;
    return window;
}

ae::Widget TakedownEditor::BuildToolbar() {
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::Widget row = ae::HBox(4.0);
    row.Padding(4.0);
    m_saveButton = ae::ToolButton("save", "Save the takedowns", "Save");
    m_saveButton.OnClick(Guard(weak, [](TakedownEditor& self) { self.Save(); }));
    row.Add(m_saveButton, Centre());
    m_undoButton = ae::ToolButton("undo", "Undo the last edit");
    m_undoButton.OnClick(Guard(weak, [](TakedownEditor& self) {
        if (self.m_document.Undo()) {
            self.Changed();
        }
    }));
    row.Add(m_undoButton, Centre());
    m_redoButton = ae::ToolButton("redo", "Redo");
    m_redoButton.OnClick(Guard(weak, [](TakedownEditor& self) {
        if (self.m_document.Redo()) {
            self.Changed();
        }
    }));
    row.Add(m_redoButton, Centre());
    return row;
}

ae::Widget TakedownEditor::BuildRowsPane() {
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::Widget column = ae::VBox(4.0);
    column.Padding(8.0);
    ae::Widget header = ae::HBox(4.0);
    header.Add(Heading("Takedowns"), ae::Slot::Aligned(AE_ALIGN_FILL, AE_ALIGN_CENTER).Stretch(1.0F));
    ae::Widget add = ae::ToolButton("plus", "Add a row at the end", "Row");
    add.OnClick(Guard(weak, [](TakedownEditor& self) { self.AddRowDialog(static_cast<int>(self.m_document.Set().rows.size()) - 1); }));
    header.Add(add, Centre());
    column.Add(header);
    column.Add(Dim("A row fits when all its start conditions hold; the search ranks the rows that fit. Click a cell to edit it."));
    m_rows.Columns({{"row", "Row", 110.0F, 60.0F, AE_ALIGN_START},
                    {"anchor", "Pair stands", 110.0F, 70.0F, AE_ALIGN_START},
                    {"tolerance", "Tolerance", 110.0F, 70.0F, AE_ALIGN_START},
                    {"when", "Fits when", 230.0F, 100.0F, AE_ALIGN_START},
                    {"attacker", "Attacker clip", 130.0F, 70.0F, AE_ALIGN_START},
                    {"victim", "Victim clip", 130.0F, 70.0F, AE_ALIGN_START},
                    {"exit", "At the end", 190.0F, 80.0F, AE_ALIGN_START},
                    {"interrupted", "When interrupted", 190.0F, 80.0F, AE_ALIGN_START},
                    {"test", "Test", 220.0F, 80.0F, AE_ALIGN_START}});
    m_rows.Cells(Guard(weak, [](TakedownEditor& self, const int row, const int col) { return self.CellText(row, col); }));
    m_rows.Sortable(false);
    m_rows.OnCellClick(Guard(weak, [](TakedownEditor& self, const ae::Event& event) { self.CellClicked(event.row, event.column, event.x, event.y); }));
    m_rows.OnContext(Guard(weak, [](TakedownEditor& self, const ae::Event& event) { self.ShowRowMenu(event.row, event.x, event.y); }));
    column.Add(m_rows, ae::Slot::Fill());
    return column;
}

ae::Widget TakedownEditor::BuildTestPane() {
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::Widget column = ae::VBox(6.0);
    column.Padding(8.0);
    column.Add(Heading("Test"));
    column.Add(Dim("Where the two characters stand (x to the right, z ahead, yaw in radians). The Test column says which rows fit."));
    const auto field = [&](const std::string& label, PlanarPose TakedownEditor::*pose, const int part) {
        const PlanarPose& current = this->*pose;
        const float value = part == 0 ? current.position.x : part == 1 ? current.position.z : current.yaw;
        ae::Widget input = ae::TextInput(FormatNumber(value), "0");
        input.OnChanged(Guard(weak, [pose, part](TakedownEditor& self, const ae::Event& event) {
            float parsed = 0.0F;
            if (!ParseFloat(event.text, parsed)) {
                return;
            }
            PlanarPose& target = self.*pose;
            (part == 0 ? target.position.x : part == 1 ? target.position.z : target.yaw) = parsed;
            self.m_testStale = true;
        }));
        column.Add(Row(label, input));
    };
    field("Attacker x", &TakedownEditor::m_attacker, 0);
    field("Attacker z", &TakedownEditor::m_attacker, 1);
    field("Attacker yaw", &TakedownEditor::m_attacker, 2);
    field("Victim x", &TakedownEditor::m_victim, 0);
    field("Victim z", &TakedownEditor::m_victim, 1);
    field("Victim yaw", &TakedownEditor::m_victim, 2);
    m_numberRows = ae::VBox(4.0);
    column.Add(m_numberRows);
    m_testResult = ae::Label("");
    m_testResult.Font("semibold");
    column.Add(m_testResult);
    return column;
}

ae::Widget TakedownEditor::BuildProblemsPane() {
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::Widget column = ae::VBox(4.0);
    column.Padding(8.0);
    column.Add(Heading("Problems"));
    std::vector<std::string> items{"(set alone)"};
    for (const std::string& library : m_libraries) {
        items.push_back(library);
    }
    m_libraryCombo = ae::Combo(items, 0);
    m_libraryCombo.OnChanged(Guard(weak, [](TakedownEditor& self, const ae::Event& event) {
        const int index = event.row - 1;
        self.m_checkAgainst = index >= 0 && index < static_cast<int>(self.m_libraries.size()) ? self.m_libraries[static_cast<std::size_t>(index)] : std::string{};
        self.Changed();
    }));
    column.Add(Row("Check against", m_libraryCombo, "An Animation Library to check the clips the rows name against"));
    m_problemSummary = Dim("");
    column.Add(m_problemSummary);
    m_problems.Columns({{"problem", "What", 640.0F, 120.0F, AE_ALIGN_START}});
    m_problems.Cells(Guard(weak, [](TakedownEditor& self, const int row, const int) -> std::string {
        if (row < 0 || row >= static_cast<int>(self.m_problemList.size())) {
            return {};
        }
        return self.m_problemList[static_cast<std::size_t>(row)].text;
    }));
    m_problems.Sortable(false);
    column.Add(m_problems, ae::Slot::Fill());
    return column;
}

std::vector<ae::MenuItem> TakedownEditor::Menus() {
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    std::vector<ae::MenuItem> menus;
    menus.push_back(ae::MenuItem::Submenu(
        "File", {ae::MenuItem::Item("Save", Guard(weak, [](TakedownEditor& self) { self.Save(); }), "Ctrl+S", "save")}));
    menus.push_back(ae::MenuItem::Submenu(
        "Edit", {ae::MenuItem::Item("Undo", Guard(weak, [](TakedownEditor& self) {
                     if (self.m_document.Undo()) {
                         self.Changed();
                     }
                 }), "Ctrl+Z", "undo"),
                 ae::MenuItem::Item("Redo", Guard(weak, [](TakedownEditor& self) {
                     if (self.m_document.Redo()) {
                         self.Changed();
                     }
                 }), "Ctrl+Y", "redo"),
                 ae::MenuItem::Sep(),
                 ae::MenuItem::Item("Add a row...", Guard(weak, [](TakedownEditor& self) {
                     self.AddRowDialog(static_cast<int>(self.m_document.Set().rows.size()) - 1);
                 }), "", "plus")}));
    menus.push_back(ae::MenuItem::Submenu(
        "Help", {ae::MenuItem::Item("A takedown row pairs an attacker's clip with a victim's clip.", {}).Disabled(),
                 ae::MenuItem::Item("It fits when its start conditions hold; the clips' names are those in the animation library.", {}).Disabled()}));
    return menus;
}

// ------------------------------------------------------------------------------------------------ frame

void TakedownEditor::Frame() {
    Refresh();
    if (m_document.IsDirty() != m_shownDirty) {
        m_shownDirty = m_document.IsDirty();
        if (m_onDirty) {
            m_onDirty(m_shownDirty);
        }
    }
}

void TakedownEditor::SetStatus(const std::string& text, const bool problem) {
    if (m_status) {
        m_status.Text(text).Color(problem ? "error" : "dim");
    }
}

void TakedownEditor::Report(const std::string& refusal) {
    if (refusal.empty()) {
        Changed();
        SetStatus({});
    } else {
        SetStatus(refusal, true);
    }
}

std::vector<std::string> TakedownEditor::GraphNumbersRead() const {
    std::vector<std::string> names;
    for (const TakedownRow& row : m_document.Set().rows) {
        for (const TraversalCondition& condition : row.pair.start) {
            if (!IsPartnerName(condition.name) && std::ranges::find(names, condition.name) == names.end()) {
                names.push_back(condition.name);
            }
        }
    }
    return names;
}

void TakedownEditor::Refresh() {
    m_saveButton.Enabled(m_document.IsDirty());
    m_undoButton.Enabled(m_document.CanUndo());
    m_redoButton.Enabled(m_document.CanRedo());
    if (m_shownRevision == m_revision && !m_testStale) {
        return;
    }
    if (m_shownRevision != m_revision) {
        m_shownRevision = m_revision;
        std::string structure;
        for (const std::string& name : GraphNumbersRead()) {
            structure += name + ";";
        }
        if (structure != m_structure || m_structure.empty()) {
            m_structure = structure.empty() ? ";" : structure;
            RebuildNumbersStrip();
        }
        std::vector<std::string> clips = LibraryClips();
        const bool checked = !m_checkAgainst.empty() && !clips.empty();
        m_problemList = checked ? m_document.Problems([&clips](const std::string& clip) { return std::ranges::find(clips, clip) != clips.end(); })
                                : m_document.Problems();
        m_problems.Rows(static_cast<int>(m_problemList.size())).Refresh();
        std::string summary = m_problemList.empty() ? "No problems." : std::to_string(m_problemList.size()) + " to look at.";
        if (!m_checkAgainst.empty() && clips.empty()) {
            summary += " The library " + m_checkAgainst + " has no clips or cannot be read, so the clips were not checked.";
        }
        m_problemSummary.Text(summary);
    }
    m_testStale = false;
    RunTest();
    m_rows.Rows(static_cast<int>(m_document.Set().rows.size())).Refresh();
}

void TakedownEditor::RebuildNumbersStrip() {
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    m_numberRows.Clear();
    const std::vector<std::string> names = GraphNumbersRead();
    std::erase_if(m_graphNumbers, [&](const auto& entry) { return std::ranges::find(names, entry.first) == names.end(); });
    for (const std::string& name : names) {
        const auto found = m_graphNumbers.find(name);
        ae::Widget field = ae::TextInput(found == m_graphNumbers.end() ? std::string{} : FormatNumber(found->second), "not set");
        field.OnChanged(Guard(weak, [name](TakedownEditor& self, const ae::Event& event) {
            double value = 0.0;
            if (ParseNumber(event.text, value)) {
                self.m_graphNumbers[name] = value;
            } else {
                self.m_graphNumbers.erase(name);
            }
            self.m_testStale = true;
        }));
        m_numberRows.Add(Row(name, field, "A number of the graph a start condition reads"));
    }
}

void TakedownEditor::RunTest() {
    const std::map<std::string, double> numbers = m_graphNumbers;
    m_test = m_document.Test(m_attacker, m_victim, [numbers](const std::string& name, double& out) {
        const auto found = numbers.find(name);
        if (found == numbers.end()) {
            return false;
        }
        out = found->second;
        return true;
    });
    std::string text;
    if (!m_test.problem.empty()) {
        text = m_test.problem;
    } else if (m_test.ranked.empty()) {
        text = "No row fits where they stand.";
    } else {
        const auto& rows = m_document.Set().rows;
        text = "Fits: ";
        for (std::size_t i = 0U; i < m_test.ranked.size(); ++i) {
            text += (i == 0U ? "" : ", ") + rows[m_test.ranked[i]].id;
        }
        text += ". Most comfortable: " + rows[m_test.ranked.front()].id + ".";
    }
    m_testResult.Text(text).Color(m_test.ranked.empty() ? "error" : "text");
}

// ------------------------------------------------------------------------------------------------ the table

std::string TakedownEditor::CellText(const int row, const int column) const {
    const TakedownRow* value = RowAt(m_document.Set(), row);
    if (value == nullptr) {
        return {};
    }
    switch (column) {
    case 0:
        return value->id;
    case 1:
        return DescribeSide(value->anchor);
    case 2:
        return FormatNumber(value->toleranceGround) + " m, " + FormatNumber(value->toleranceTurn) + " rad";
    case 3: {
        std::string text;
        for (const TraversalCondition& condition : value->pair.start) {
            text += (text.empty() ? "" : "  and  ") + DescribeCondition(condition);
        }
        return text.empty() ? "anywhere" : text;
    }
    case 4:
        return value->pair.roles.size() > 0U ? value->pair.roles[0].clip : std::string{};
    case 5:
        return value->pair.roles.size() > 1U ? value->pair.roles[1].clip : std::string{};
    case 6:
        return "A: " + DescribeHandoff(value->exit.attacker) + "  V: " + DescribeHandoff(value->exit.victim);
    case 7:
        return "A: " + DescribeHandoff(value->interrupted.attacker) + "  V: " + DescribeHandoff(value->interrupted.victim);
    default:
        break;
    }
    if (static_cast<std::size_t>(row) >= m_test.rows.size()) {
        return {};
    }
    const TakedownTestRow& test = m_test.rows[static_cast<std::size_t>(row)];
    if (!test.fits) {
        return test.reason;
    }
    const bool best = !m_test.ranked.empty() && m_test.ranked.front() == static_cast<std::size_t>(row);
    return std::string(best ? "BEST" : "fits") + (test.ready ? ", in place" : ", needs to move (" + FormatNumber(test.attackerGround) + " / " + FormatNumber(test.victimGround) + " m)");
}

void TakedownEditor::CellClicked(const int row, const int column, const float x, const float y) {
    switch (column) {
    case 0:
        ShowRowMenu(row, x, y);
        break;
    case 1:
        ShowAnchorMenu(row, x, y);
        break;
    case 2:
        ToleranceDialog(row);
        break;
    case 3:
        ShowConditionsMenu(row, x, y);
        break;
    case 4:
        ShowClipMenu(row, TakedownWho::Attacker, x, y);
        break;
    case 5:
        ShowClipMenu(row, TakedownWho::Victim, x, y);
        break;
    case 6:
        ShowHandoffMenu(row, HandoffSlot::Exit, x, y);
        break;
    case 7:
        ShowHandoffMenu(row, HandoffSlot::Interrupted, x, y);
        break;
    default:
        break;
    }
}

void TakedownEditor::ShowRowMenu(const int row, const float x, const float y) {
    const auto& rows = m_document.Set().rows;
    if (RowAt(m_document.Set(), row) == nullptr) {
        return;
    }
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    const std::size_t index = static_cast<std::size_t>(row);
    std::vector<ae::MenuItem> items;
    items.push_back(ae::MenuItem::Item("Rename...", Guard(weak, [index](TakedownEditor& self) {
                        const auto& all = self.m_document.Set().rows;
                        if (index >= all.size()) {
                            return;
                        }
                        self.AskText("Rename row", "Name", all[index].id, "Rename", [weak = self.weak_from_this(), index](const std::string& name) {
                            if (const auto editor = weak.lock()) {
                                editor->Report(editor->m_document.RenameRow(index, name));
                            }
                        });
                    }), "", "settings"));
    items.push_back(ae::MenuItem::Item("Add a row below...", Guard(weak, [row](TakedownEditor& self) { self.AddRowDialog(row); }), "", "plus"));
    items.push_back(ae::MenuItem::Item("Duplicate", Guard(weak, [index](TakedownEditor& self) { self.Report(self.m_document.DuplicateRow(index)); }), "", "duplicate"));
    items.push_back(ae::MenuItem::Item("Clip anchors...", Guard(weak, [row](TakedownEditor& self) { self.AnchorsDialog(row); })));
    items.push_back(ae::MenuItem::Sep());
    ae::MenuItem up = ae::MenuItem::Item("Move up", Guard(weak, [index](TakedownEditor& self) { self.Report(self.m_document.MoveRow(index, index - 1U)); }));
    up.enabled = index > 0U;
    ae::MenuItem down = ae::MenuItem::Item("Move down", Guard(weak, [index](TakedownEditor& self) { self.Report(self.m_document.MoveRow(index, index + 1U)); }));
    down.enabled = index + 1U < rows.size();
    items.push_back(std::move(up));
    items.push_back(std::move(down));
    items.push_back(ae::MenuItem::Sep());
    ae::MenuItem remove = ae::MenuItem::Item("Remove", Guard(weak, [index](TakedownEditor& self) { self.Report(self.m_document.RemoveRow(index)); }), "", "trash");
    remove.enabled = rows.size() > 1U;
    items.push_back(std::move(remove));
    ae::ShowMenu(items, x, y);
}

void TakedownEditor::ShowAnchorMenu(const int row, const float x, const float y) {
    if (RowAt(m_document.Set(), row) == nullptr) {
        return;
    }
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    const std::size_t index = static_cast<std::size_t>(row);
    std::vector<ae::MenuItem> items;
    for (const AnchorSide side : {AnchorSide::Between, AnchorSide::Attacker, AnchorSide::Victim}) {
        items.push_back(ae::MenuItem::Item(DescribeSide(side), Guard(weak, [index, side](TakedownEditor& self) {
                                               self.Report(self.m_document.SetAnchorSide(index, side));
                                           })));
    }
    ae::ShowMenu(items, x, y);
}

void TakedownEditor::ShowConditionsMenu(const int row, const float x, const float y) {
    const TakedownRow* value = RowAt(m_document.Set(), row);
    if (value == nullptr) {
        return;
    }
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    const std::size_t index = static_cast<std::size_t>(row);
    std::vector<ae::MenuItem> items;
    items.push_back(ae::MenuItem::Item("Add a condition...", Guard(weak, [row](TakedownEditor& self) { self.ConditionDialog(row, -1); }), "", "plus"));
    std::vector<ae::MenuItem> edit;
    std::vector<ae::MenuItem> remove;
    for (std::size_t i = 0U; i < value->pair.start.size(); ++i) {
        const std::string text = DescribeCondition(value->pair.start[i]);
        const int condition = static_cast<int>(i);
        edit.push_back(ae::MenuItem::Item(text, Guard(weak, [row, condition](TakedownEditor& self) { self.ConditionDialog(row, condition); })));
        remove.push_back(ae::MenuItem::Item(text, Guard(weak, [index, i](TakedownEditor& self) {
                             self.Report(self.m_document.RemoveStartCondition(index, i));
                         })));
    }
    items.push_back(ae::MenuItem::Submenu("Edit a condition", std::move(edit)));
    items.push_back(ae::MenuItem::Submenu("Remove a condition", std::move(remove)));
    ae::ShowMenu(items, x, y);
}

void TakedownEditor::ShowClipMenu(const int row, const TakedownWho who, const float x, const float y) {
    if (RowAt(m_document.Set(), row) == nullptr) {
        return;
    }
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    const std::size_t index = static_cast<std::size_t>(row);
    std::vector<ae::MenuItem> items;
    items.push_back(ae::MenuItem::Item("Type a name...", Guard(weak, [index, who](TakedownEditor& self) {
                        const auto& all = self.m_document.Set().rows;
                        if (index >= all.size() || all[index].pair.roles.size() < 2U) {
                            return;
                        }
                        const std::string current = all[index].pair.roles[who == TakedownWho::Attacker ? 0U : 1U].clip;
                        self.AskText(std::string("Clip of the ") + WhoName(who), "Clip name", current, "Apply",
                                     [weak = self.weak_from_this(), index, who](const std::string& name) {
                                         if (const auto editor = weak.lock()) {
                                             editor->Report(editor->m_document.SetClip(index, who, name));
                                         }
                                     });
                    }), "", "settings"));
    const std::vector<std::string> clips = LibraryClips();
    if (clips.empty()) {
        items.push_back(ae::MenuItem::Item("Choose an animation library under Problems to pick from its clips.", {}).Disabled());
        ae::ShowMenu(items, x, y);
        return;
    }
    items.push_back(ae::MenuItem::Sep());
    for (const std::string& clip : clips) {
        items.push_back(ae::MenuItem::Item(clip, Guard(weak, [index, who, clip](TakedownEditor& self) {
                                               self.Report(self.m_document.SetClip(index, who, clip));
                                           }),
                                           "", "anim_clip"));
    }
    ae::ShowMenu(items, x, y);
}

void TakedownEditor::ShowHandoffMenu(const int row, const HandoffSlot slot, const float x, const float y) {
    if (RowAt(m_document.Set(), row) == nullptr) {
        return;
    }
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    std::vector<ae::MenuItem> items;
    for (const TakedownWho who : {TakedownWho::Attacker, TakedownWho::Victim}) {
        const std::string name = who == TakedownWho::Attacker ? "The attacker..." : "The victim...";
        items.push_back(ae::MenuItem::Item(name, Guard(weak, [row, slot, who](TakedownEditor& self) { self.HandoffDialog(row, slot, who); }), "", "settings"));
    }
    ae::ShowMenu(items, x, y);
}

// ------------------------------------------------------------------------------------------------ dialogs

void TakedownEditor::AskText(const std::string& title, const std::string& label, const std::string& initial, const std::string& accept,
                             std::function<void(const std::string&)> onAccepted) {
    const ae::Widget field = ae::TextInput(initial, label);
    ae::Widget form = ae::VBox(6.0);
    form.Padding(8.0);
    form.Add(Row(label, field));
    ae::ShowDialog(title, form,
                   {{"Cancel", false, {}},
                    {accept, true, [field, onAccepted = std::move(onAccepted)] { onAccepted(Trim(field.GetText())); }}},
                   380.0F);
}

void TakedownEditor::AddRowDialog(const int after) {
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    AskText("Add Row", "Name", {}, "Add", [weak, after](const std::string& id) {
        if (const auto editor = weak.lock()) {
            editor->Report(editor->m_document.AddRow(after, id));
        }
    });
}

void TakedownEditor::ToleranceDialog(const int row) {
    const TakedownRow* value = RowAt(m_document.Set(), row);
    if (value == nullptr) {
        return;
    }
    const ae::Widget ground = ae::TextInput(FormatNumber(value->toleranceGround), "metres");
    const ae::Widget turn = ae::TextInput(FormatNumber(value->toleranceTurn), "radians");
    ae::Widget form = ae::VBox(6.0);
    form.Padding(8.0);
    form.Add(Dim("How far each character may stand from where its clip wants it for the row to start at once."));
    form.Add(Row("Ground", ground, "Metres on the ground"));
    form.Add(Row("Turn", turn, "Radians of facing"));
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::ShowDialog("Tolerance", form,
                   {{"Cancel", false, {}},
                    {"Apply", true, Guard(weak, [row, ground, turn](TakedownEditor& self) {
                         float g = 0.0F;
                         float t = 0.0F;
                         if (!ParseFloat(ground.GetText(), g) || !ParseFloat(turn.GetText(), t)) {
                             self.SetStatus("The tolerance needs two numbers.", true);
                             return;
                         }
                         self.Report(self.m_document.SetTolerance(static_cast<std::size_t>(row), g, t));
                     })}},
                   400.0F);
}

void TakedownEditor::ConditionDialog(const int row, const int condition) {
    const TakedownRow* value = RowAt(m_document.Set(), row);
    if (value == nullptr || condition >= static_cast<int>(value->pair.start.size())) {
        return;
    }
    TraversalCondition current;
    current.name = "partner.distance";
    current.hasMin = current.hasMax = true;
    current.min = 0.0;
    current.max = 2.5;
    if (condition >= 0) {
        current = value->pair.start[static_cast<std::size_t>(condition)];
    }
    const ae::Widget number = ae::TextInput(current.name, "A number the row reads");
    const ae::Widget low = ae::TextInput(current.hasMin ? FormatNumber(current.min) : "", "empty: open");
    const ae::Widget high = ae::TextInput(current.hasMax ? FormatNumber(current.max) : "", "empty: open");
    ae::Widget form = ae::VBox(6.0);
    form.Padding(8.0);
    form.Add(Dim("Partner numbers: partner.distance, partner.height, partner.bearing, partner.facing, partner.angle, partner.turn."));
    form.Add(Dim("Any other name is a number of the graph (give it a value in the test strip)."));
    form.Add(Row("Number", number, "A partner number or a graph parameter"));
    form.Add(Row("From", low, "The lowest value that fits, included; empty for no lower limit"));
    form.Add(Row("To", high, "The highest value that fits, included; empty for no upper limit"));
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::ShowDialog(condition >= 0 ? "Edit Condition" : "Add Condition", form,
                   {{"Cancel", false, {}},
                    {"Apply", true, Guard(weak, [row, condition, number, low, high](TakedownEditor& self) {
                         TraversalCondition parsed;
                         parsed.name = Trim(number.GetText());
                         if (!Trim(low.GetText()).empty() && !(parsed.hasMin = ParseNumber(low.GetText(), parsed.min))) {
                             self.SetStatus("\"From\" is not a number.", true);
                             return;
                         }
                         if (!Trim(high.GetText()).empty() && !(parsed.hasMax = ParseNumber(high.GetText(), parsed.max))) {
                             self.SetStatus("\"To\" is not a number.", true);
                             return;
                         }
                         const std::size_t index = static_cast<std::size_t>(row);
                         self.Report(condition >= 0 ? self.m_document.SetStartCondition(index, static_cast<std::size_t>(condition), parsed)
                                                    : self.m_document.AddStartCondition(index, parsed));
                     })}},
                   520.0F);
}

void TakedownEditor::HandoffDialog(const int row, const HandoffSlot slot, const TakedownWho who) {
    const TakedownRow* value = RowAt(m_document.Set(), row);
    if (value == nullptr) {
        return;
    }
    const HandoffPair& pair = slot == HandoffSlot::Exit ? value->exit : value->interrupted;
    const Handoff& current = who == TakedownWho::Attacker ? pair.attacker : pair.victim;
    const ae::Widget kind = ae::Combo({"Release (back to the graph)", "Ragdoll", "Clip"}, static_cast<int>(current.kind));
    const ae::Widget clip = ae::TextInput(current.clip, "only for Clip");
    const ae::Widget blend = ae::TextInput(FormatNumber(current.blend), "seconds, 0 to 10");
    const ae::Widget ix = ae::TextInput(FormatNumber(current.impulse.x), "right, m/s");
    const ae::Widget iy = ae::TextInput(FormatNumber(current.impulse.y), "up, m/s");
    const ae::Widget iz = ae::TextInput(FormatNumber(current.impulse.z), "ahead, m/s");
    ae::Widget form = ae::VBox(6.0);
    form.Padding(8.0);
    form.Add(Dim(std::string("What happens to the ") + WhoName(who) + (slot == HandoffSlot::Exit ? " when the clip ends." : " when the takedown is interrupted.")));
    form.Add(Row("Then", kind));
    form.Add(Row("Clip", clip, "The clip played after, for Clip"));
    form.Add(Row("Blend", blend, "Seconds to blend, 0 to 10"));
    form.Add(Row("Push right", ix, "Ragdoll start velocity in the character's own frame, m/s"));
    form.Add(Row("Push up", iy));
    form.Add(Row("Push ahead", iz));
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::ShowDialog("Handoff of the " + std::string(WhoName(who)), form,
                   {{"Cancel", false, {}},
                    {"Apply", true, Guard(weak, [row, slot, who, kind, clip, blend, ix, iy, iz](TakedownEditor& self) {
                         Handoff parsed;
                         const int selected = kind.SelectedIndex();
                         parsed.kind = selected == 1 ? HandoffKind::Ragdoll : selected == 2 ? HandoffKind::Clip : HandoffKind::Release;
                         if (parsed.kind == HandoffKind::Clip) {
                             parsed.clip = Trim(clip.GetText());
                         }
                         if (!ParseFloat(blend.GetText(), parsed.blend)) {
                             self.SetStatus("\"Blend\" is not a number.", true);
                             return;
                         }
                         if (parsed.kind == HandoffKind::Ragdoll &&
                             (!ParseFloat(ix.GetText(), parsed.impulse.x) || !ParseFloat(iy.GetText(), parsed.impulse.y) || !ParseFloat(iz.GetText(), parsed.impulse.z))) {
                             self.SetStatus("The push needs three numbers.", true);
                             return;
                         }
                         self.Report(self.m_document.SetHandoff(static_cast<std::size_t>(row), slot, who, parsed));
                     })}},
                   460.0F);
}

void TakedownEditor::AnchorsDialog(const int row) {
    const TakedownRow* value = RowAt(m_document.Set(), row);
    if (value == nullptr || value->pair.roles.size() < 2U) {
        return;
    }
    std::vector<ae::Widget> fields;
    ae::Widget form = ae::VBox(6.0);
    form.Padding(8.0);
    form.Add(Dim("Where each clip is built around, in the clip's own root frame (x right, y up, z ahead, yaw in radians)."));
    for (std::size_t who = 0U; who < 2U; ++who) {
        const PlanarPose& anchor = value->pair.roles[who].anchor;
        const std::string name = who == 0U ? "Attacker" : "Victim";
        const float parts[4] = {anchor.position.x, anchor.position.y, anchor.position.z, anchor.yaw};
        const char* labels[4] = {" x", " y", " z", " yaw"};
        for (int i = 0; i < 4; ++i) {
            fields.push_back(ae::TextInput(FormatNumber(parts[i]), "0"));
            form.Add(Row(name + labels[i], fields.back()));
        }
    }
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::ShowDialog("Clip Anchors", form,
                   {{"Cancel", false, {}},
                    {"Apply", true, Guard(weak, [row, fields](TakedownEditor& self) {
                         PlanarPose anchors[2];
                         for (std::size_t who = 0U; who < 2U; ++who) {
                             float parts[4] = {};
                             for (std::size_t i = 0U; i < 4U; ++i) {
                                 if (!ParseFloat(fields[who * 4U + i].GetText(), parts[i])) {
                                     self.SetStatus("Every anchor value needs a number.", true);
                                     return;
                                 }
                             }
                             anchors[who].position = Math::Vector3{parts[0], parts[1], parts[2]};
                             anchors[who].yaw = parts[3];
                         }
                         const std::size_t index = static_cast<std::size_t>(row);
                         std::string refusal = self.m_document.SetRoleAnchor(index, TakedownWho::Attacker, anchors[0]);
                         if (refusal.empty()) {
                             refusal = self.m_document.SetRoleAnchor(index, TakedownWho::Victim, anchors[1]);
                         }
                         self.Report(refusal);
                     })}},
                   460.0F);
}

// ------------------------------------------------------------------------------------------------ the project

std::vector<std::string> TakedownEditor::ProjectLibraries() const {
    std::vector<std::string> paths;
    for (const ae::ProjectFile& file : ae::ListFiles(".aeanimlib")) {
        paths.push_back(file.path);
    }
    std::ranges::sort(paths);
    return paths;
}

std::vector<std::string> TakedownEditor::LibraryClips() const {
    std::vector<std::string> names;
    if (m_checkAgainst.empty()) {
        return names;
    }
    for (const ClipName& clip : ReadLibraryClipNames(m_checkAgainst)) {
        names.push_back(clip.name);
    }
    return names;
}

// ------------------------------------------------------------------------------------------------ saving and closing

void TakedownEditor::Save() {
    const DocumentResult result = m_document.Save();
    Changed();
    SetStatus(result.IsOk() ? "Saved." : result.message, !result.IsOk());
}

void TakedownEditor::RequestClose(std::function<void()> onClosed) {
    if (m_closeAsked) {
        return;
    }
    if (!m_document.IsDirty()) {
        onClosed();
        return;
    }
    m_closeAsked = true;
    m_onClosed = std::move(onClosed);
    const std::weak_ptr<TakedownEditor> weak = weak_from_this();
    ae::Widget content = ae::Label("These takedowns have unsaved changes.");
    content.Padding(8.0);
    std::vector<ae::DialogButton> buttons;
    buttons.push_back({"Cancel", false, Guard(weak, [](TakedownEditor& self) { self.m_closeAsked = false; })});
    buttons.push_back({"Don't Save", false, Guard(weak, [](TakedownEditor& self) {
                           self.m_closeAsked = false;
                           if (self.m_onClosed) {
                               self.m_onClosed();
                           }
                       })});
    buttons.push_back({"Save", true, Guard(weak, [](TakedownEditor& self) {
                           self.m_closeAsked = false;
                           self.Save();
                           if (!self.m_document.IsDirty() && self.m_onClosed) {
                               self.m_onClosed();
                           }
                       })});
    ae::ShowDialog("Close Takedowns", content, std::move(buttons), 420.0F);
}

} // namespace AE::PoseDrive

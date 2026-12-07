// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// Fixture for the C++ wrapper: a plugin written only against ae_plugin.hpp. It builds a panel, answers its events with
// std::function and reports through "ae.report.v1".

#include "ae_plugin.hpp"

namespace {

struct ReportService {
    AeServiceHeader header;
    void (*note)(const char* what);
};

void Note(const std::string& what) {
    const auto* report = static_cast<const ReportService*>(ae::Plugin::Host()->getService(ae::Plugin::Host(), "ae.report.v1"));
    if (report != nullptr && report->note != nullptr) {
        report->note(what.c_str());
    }
}

ae::Widget g_root;

int Initialize() {
    g_root = ae::VBox(4.0);
    ae::Widget input = ae::TextInput("", "name");
    input.OnCommit([](const ae::Event& event) { Note("commit " + event.text); });
    ae::Widget button = ae::Button("Go", "play");
    button.OnClick([] { Note("clicked"); });
    ae::Table table;
    table.Columns({{"a", "A", 80.0F, 40.0F, AE_ALIGN_START}}).Cells([](int row, int column) {
        return "r" + std::to_string(row) + "c" + std::to_string(column);
    });
    table.Rows(3);
    table.Sortable(false);
    table.OnCellClick([](const ae::Event& event) {
        Note("cell " + std::to_string(event.row) + "," + std::to_string(event.column) + " at " + std::to_string(static_cast<int>(event.x)));
    });
    g_root.Add(input).Add(button).Add(table, ae::Slot::Fill());
    Note("root=" + std::to_string(g_root.Id()));
    return 0;
}

void Shutdown() {
    g_root = ae::Widget{};
    Note("shutdown");
}

const char* const kCapabilities[] = {"ae.editor.ui"};

} // namespace

AE_DEFINE_PLUGIN("ae.test-cpp", "C++ Wrapper Fixture", 1U, 0U, 0U, kCapabilities, Initialize, Shutdown)

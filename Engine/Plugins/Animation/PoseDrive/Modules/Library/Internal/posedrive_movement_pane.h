// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_plugin.hpp"
#include "posedrive_document.h"
#include "posedrive_movement.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace AE::PoseDrive {

/// The Movement tab of the Pose Database editor: the movement categories the database offers, one card each (a speed
/// range, a direction range, the conditions on the environment or the graph, the tags it searches), and a test panel
/// with plain sliders that says which category wins for a made-up speed, direction and environment, and how many clips
/// that environment refuses. Every edit goes to the document as one undo step.
class MovementPane final : public std::enable_shared_from_this<MovementPane> {
public:
    /// `changed` is called after an edit reached the document (the editor shows it dirty).
    MovementPane(PoseDatabaseDocument& document, std::function<void()> changed);

    [[nodiscard]] ae::Widget Build();
    /// Once a frame while shown: follows the document (an undo, a schema edit) and the test sliders.
    void Refresh();

private:
    /// One edit of the card list. Returns false and says why when the document refuses it.
    void Apply(const std::function<void(std::vector<MovementCategory>&)>& edit);
    [[nodiscard]] std::vector<MovementCategory> Parsed() const;
    void Commit(const std::vector<MovementCategory>& categories);

    void RebuildCards();
    [[nodiscard]] ae::Widget BuildCard(std::size_t index, const MovementCategory& category);
    void RebuildTest();
    void UpdateTest();
    void AddCategory();
    void AddCondition(std::size_t index, float x, float y);
    void AskName(const std::string& title, const std::string& label, const std::string& initial, std::function<void(const std::string&)> accepted);
    [[nodiscard]] std::string Signature() const;

    PoseDatabaseDocument& m_document;
    std::function<void()> m_changed;
    std::string m_signature;
    std::string m_testSignature;
    bool m_testStale = true;

    ae::Widget m_cards;
    ae::Widget m_summary;
    ae::Widget m_testBox;
    ae::Widget m_testResult;
    ae::Widget m_testClips;
    ae::Widget m_speedLabel;
    ae::Widget m_directionLabel;
    std::vector<ae::Widget> m_badges;     // by card: "wins now"
    std::vector<ae::Widget> m_warnings;   // by card: what is wrong with it

    float m_testSpeed = 0.0F;
    float m_testDirection = 0.0F;
    std::map<std::string, double> m_testNumbers;
};

} // namespace AE::PoseDrive

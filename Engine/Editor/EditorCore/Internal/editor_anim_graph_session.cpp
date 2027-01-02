// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// The Animation Graph's session, apart from how it is drawn: which AnimationGraph the Entity
// Editor's dock shows, the skeleton its preview runs on, the preview itself (the tree stepped on
// the skeleton's runtime pose, never saved) and its log, and the one-undo-step edit every change
// goes through.

#include "editor.h"
#include "model_animations.h"
#include "animation_graph_editing.h"
#include "animation_external_node.h"
#include "editor_trace_graph_persistence.h"
#include <unordered_set>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <stdexcept>
#include <utility>
#include <vector>

#include "animation_clip_asset.h"
#include "animation_driver_component.h"
#include "animation_graph.h"
#include "player_camera_gimbal.h"
#include "animation_graph_component.h"
#include "animation_library_asset.h"
#include "animation_sequencer_component.h"
#include "hierarchy_component.h"
#include "name_component.h"
#include "scene_component_metadata.h"
#include "skeleton_3d.h"
#include "type_metadata.h"

namespace AE::Editor {
namespace {

using Kind = Scene::AnimationGraphNodeKind;
using Scene::AnimationGraphNode;
using Scene::AnimationParameterType;
using Scene::AnimationParameter;

struct AnimationGraphClipLoadPayload final {
    Asset::AnimationClipAsset clip;
    bool loaded = false;
};

} // namespace

const std::string& Editor::AnimationClipName(const Asset::AssetGuid clip) {
    auto [it, added] = m_animGraph.clipNames.try_emplace(clip.value);
    if (added && clip != Asset::AssetGuid{}) {
        it->second = Asset::AssetDisplayName(m_services->GetAssetDatabase().Resolve(clip));
    }
    return it->second;
}

void Editor::RecordAnimationGraphPreview(const Scene::AnimationGraphComponent& tree) {
    AnimationGraphViewState& view = m_animGraph;
    constexpr std::size_t kLogLines = 80U;
    constexpr std::size_t kHistorySamples = 180U;
    const auto log = [&view](std::string text, const bool stateChange) {
        view.previewLog.push_back(AnimationGraphViewState::PreviewLogLine{view.previewClock, std::move(text), stateChange});
        if (view.previewLog.size() > kLogLines) {
            view.previewLog.erase(view.previewLog.begin());
        }
    };
    for (const std::string& event : tree.firedEvents) {
        log("event  " + event, false);
    }
    if (tree.nodeStates.size() == tree.nodes.size()) {
        for (std::size_t index = 0U; index < tree.nodes.size(); ++index) {
            const AnimationGraphNode& machine = tree.nodes[index];
            if (machine.kind != Kind::StateMachine) {
                continue;
            }
            const std::uint32_t active = tree.nodeStates[index].activeState;
            const auto [it, added] = view.previewActive.try_emplace(machine.id, active);
            if (added || it->second == active) {
                continue;
            }
            const auto nameOf = [&tree, &machine](const std::uint32_t slot) {
                if (slot < machine.inputs.size()) {
                    const auto child = std::ranges::find(tree.nodes, machine.inputs[slot], &AnimationGraphNode::id);
                    if (child != tree.nodes.end() && !child->name.empty()) {
                        return child->name;
                    }
                }
                return AnimationGraphSlotLabel(Kind::StateMachine, slot);
            };
            // Which machine only matters when there are several.
            const bool several = std::ranges::count(tree.nodes, Kind::StateMachine, &AnimationGraphNode::kind) > 1;
            const std::string owner = several ? (machine.name.empty() ? std::string{"State Machine"} : machine.name) + ": " : "";
            log(owner + nameOf(it->second) + " -> " + nameOf(active), true);
            it->second = active;
        }
    }
    for (const AnimationParameter& parameter : tree.parameters) {
        if (parameter.type != AnimationParameterType::Float) {
            continue;
        }
        std::vector<float>& samples = view.parameterHistory[parameter.name];
        samples.push_back(parameter.value);
        if (samples.size() > kHistorySamples) {
            samples.erase(samples.begin());
        }
    }
}

void Editor::StopAnimationGraphPreview() {
    Scene::IEntityManager& entityManager = m_services->GetEntityManager();
    if (m_animGraph.previewSkeleton != Scene::kInvalidEntity && entityManager.IsAlive(m_animGraph.previewSkeleton) &&
        entityManager.HasComponent<Scene::Skeleton3DComponent>(m_animGraph.previewSkeleton)) {
        entityManager.GetComponent<Scene::Skeleton3DComponent>(m_animGraph.previewSkeleton).pose.clear();
    }
    m_animGraph.previewSkeleton = Scene::kInvalidEntity;
    m_animGraph.previewRefreshHeld = true;
    if (m_animGraph.tree != Scene::kInvalidEntity && entityManager.IsAlive(m_animGraph.tree) &&
        entityManager.HasComponent<Scene::AnimationGraphComponent>(m_animGraph.tree)) {
        // Back to the start, so the next preview (and Play) begins from the entry state.
        entityManager.GetComponent<Scene::AnimationGraphComponent>(m_animGraph.tree).nodeStates.clear();
    }
}

bool Editor::EditAnimationGraph(const Scene::Entity tree,
                                const std::function<void(Scene::AnimationGraphComponent&)>& change) {
    if (!IsAuthoringCommandAllowed()) {
        return false;
    }
    Scene::IEntityManager& entityManager = m_services->GetEntityManager();
    if (!entityManager.IsAlive(tree) || !entityManager.HasComponent<Scene::AnimationGraphComponent>(tree)) {
        return false;
    }
    const Core::TypeMetadataEntry* const entry = Scene::GetSceneComponentMetadataRegistry().FindTypeByIndex(
        std::type_index(typeid(Scene::AnimationGraphComponent)));
    if (entry == nullptr || !entry->HasFactory()) {
        return false;
    }
    auto& component = entityManager.GetComponent<Scene::AnimationGraphComponent>(tree);
    Scene::AnimationGraphComponent original;
    CopyAnimationGraphSettings(component, original);
    Core::TypeInstance before = Core::TypeInstance::Clone(*entry, &original);
    if (!before.IsValid()) {
        return false;
    }
    change(component);
    if (component.HasSameSettings(original)) {
        return false;
    }
    const std::string problem = Scene::DescribeAnimationGraphProblem(component);
    Scene::AnimationGraphComponent edited;
    CopyAnimationGraphSettings(component, edited);
    Core::TypeInstance after = Core::TypeInstance::Clone(*entry, &edited);
    if (!problem.empty() || !after.IsValid()) {
        CopyAnimationGraphSettings(original, component);
        m_animGraph.status = problem.empty() ? std::string{"That change could not be recorded."} : problem;
        return false;
    }
    UpdateAnimationGraphPlaybackAfterEdit(original, component);
    if (m_animGraph.tree == tree) {
        m_animGraph.previewRefreshHeld = true;
    }
    const EditorSelectionSnapshot selection = CaptureSelectionSnapshot();
    const bool dirtyBefore = m_sceneDirty;
    m_sceneDirty = true;
    RecordHistory(ComponentPropertyHistoryEntry{tree, entry, std::move(before), std::move(after), selection,
                                                      selection, dirtyBefore, true});
    return true;
}

// Trace can address one explicit level-owned authored node. It never guesses a
// source asset from the current selection or from the local node ID alone.
void Editor::BeginTraceGraphSources(const std::vector<Scene::Entity>& roots) {
    m_traceGraphSources.clear();
    if (m_traceGraphEdit && !m_traceGraphEdit->applied) m_traceGraphEdit.reset();
    m_traceGraphScene.clear();
    if (m_sceneDirty || m_entityDocumentActive || m_activeScenePath.empty() ||
        m_componentPropertyPreview || roots.empty()) return;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(m_activeScenePath, ec) || ec) return;
    m_traceGraphScene = m_activeScenePath;
    auto& entities = m_services->GetEntityManager();
    std::size_t nodeBudget = 1024;
    entities.ForEach<Scene::AnimationGraphComponent>([&](Scene::Entity owner, Scene::AnimationGraphComponent& graph) {
        // Asset instances require editing the owning prefab document, not the
        // transient level copy. Do not silently overwrite a shared asset.
        if (!nodeBudget || !IsDocumentEntity(owner) || IsSealedHierarchyRow(owner) ||
            ResolveHierarchyRowOwner(owner) != owner || m_traceGraphSources.size() >= 256) return;
        EditorSelectionPath path;
        bool found = false;
        for (std::size_t root = 0; root < roots.size(); ++root) {
            path = {root, {}};
            if (FindSelectionPath(roots[root], owner, path.childIndices)) { found = true; break; }
        }
        if (!found) return;
        TraceGraphSource source{owner, std::move(path), {}};
        for (const auto& node : graph.nodes) {
            if (nodeBudget == 0) break;
            if (node.kind == Kind::External) {
                source.nodes.push_back({node.id, node.externalType, node.externalParameters});
                --nodeBudget;
            }
        }
        if (!source.nodes.empty()) m_traceGraphSources.push_back(std::move(source));
    });
    // Preserve saved Undo/Redo across another Play when the exact authored
    // entity can be mapped through the new snapshot. No old live handle is
    // carried across the destroy/restore boundary.
    const auto prepare = [&](const std::shared_ptr<TraceGraphEdit>& edit) {
        if (!edit || !edit->applied || edit->restorePending || edit->scene != m_traceGraphScene) return;
        const auto source = std::ranges::find(m_traceGraphSources, edit->restoredOwner, &TraceGraphSource::liveOwner);
        if (source != m_traceGraphSources.end() && std::ranges::any_of(source->nodes, [&](const auto& n) {
                return n.id == edit->nodeId && n.externalType == edit->type;
            })) {
            edit->path = source->path;
            edit->restorePending = true;
        }
        edit->restoredOwner = Scene::kInvalidEntity;
    };
    prepare(m_traceGraphEdit);
    for (const auto* history : {&m_undoHistory, &m_redoHistory})
        for (const auto& item : *history)
            if (const auto* entry = std::get_if<TraceGraphHistoryEntry>(&item)) prepare(entry->edit);
}

void Editor::RestoreTraceGraphSource(const std::vector<Scene::Entity>& roots) {
    m_traceGraphSources.clear();
    const bool sameDocument = m_traceGraphScene == m_activeScenePath && !m_entityDocumentActive;
    auto& entities = m_services->GetEntityManager();
    // No additional serialization when nobody pinned a decision.
    bool pending = m_traceGraphEdit && m_traceGraphEdit->restorePending;
    for (const auto* history : {&m_undoHistory, &m_redoHistory})
        for (const auto& item : *history)
            if (const auto* entry = std::get_if<TraceGraphHistoryEntry>(&item))
                pending |= entry->edit && entry->edit->restorePending;
    if (!pending) return;
    const auto disk = sameDocument ? TraceGraphPersistence::TraceReadScene(m_traceGraphScene) : std::nullopt;
    const auto payload = disk ? m_services->GetSceneSerializer().SavePayloadToMemory(entities, roots, Asset::AssetKind::Scene)
                              : std::nullopt;
    const auto restore = [&](const std::shared_ptr<TraceGraphEdit>& edit) {
        if (!edit || !std::exchange(edit->restorePending, false) || edit->scene != m_activeScenePath) return;
        if (!disk || !payload || *disk != *payload) return;
        const auto entity = ResolveSelectionPath(edit->path, roots);
        if (!entities.IsAlive(entity) || !entities.HasComponent<Scene::AnimationGraphComponent>(entity)) return;
        const auto& nodes = entities.GetComponent<Scene::AnimationGraphComponent>(entity).nodes;
        const auto node = std::ranges::find(nodes, edit->nodeId, &AnimationGraphNode::id);
        if (node == nodes.end() || node->externalType != edit->type) return;
        if (!edit->applied) {
            if (node->externalParameters != edit->before) return;
            edit->expectedRevision = TraceGraphPersistence::TracePayloadRevision(*payload);
        }
        edit->restoredOwner = entity;
    };
    restore(m_traceGraphEdit);
    for (const auto* history : {&m_undoHistory, &m_redoHistory})
        for (const auto& item : *history)
            if (const auto* entry = std::get_if<TraceGraphHistoryEntry>(&item)) restore(entry->edit);
}

// Every write is authorized by one UI action, checked against the actual
// authored document and current on-disk payload, and published atomically by
// the production SceneSerializer. No arbitrary plugin-supplied file path.
bool Editor::PersistTraceGraphEdit(TraceGraphEdit& edit, bool forward) {
    if (!IsAuthoringCommandAllowed() || m_sceneDirty || m_entityDocumentActive ||
        m_componentPropertyPreview || edit.scene != m_activeScenePath ||
        edit.restoredOwner == Scene::kInvalidEntity) return false;
    auto& entities = m_services->GetEntityManager();
    if (!entities.IsAlive(edit.restoredOwner) || !IsDocumentEntity(edit.restoredOwner) ||
        !entities.HasComponent<Scene::AnimationGraphComponent>(edit.restoredOwner) ||
        IsSealedHierarchyRow(edit.restoredOwner) || ResolveHierarchyRowOwner(edit.restoredOwner) != edit.restoredOwner)
        return false;
    auto& graph = entities.GetComponent<Scene::AnimationGraphComponent>(edit.restoredOwner);
    auto node = std::ranges::find(graph.nodes, edit.nodeId, &AnimationGraphNode::id);
    const auto& expected = forward ? edit.before : edit.after;
    const auto& wanted = forward ? edit.after : edit.before;
    if (node == graph.nodes.end() || node->kind != Kind::External || node->externalType != edit.type ||
        node->externalParameters != expected || wanted == expected || !Scene::AnimationExternalNodes().Find(edit.type))
        return false;
    Scene::AnimationGraphComponent original;
    CopyAnimationGraphSettings(graph, original);
    if (!TraceGraphPersistence::WriteGraph(entities, m_services->GetSceneSerializer(),
            edit.scene, GetDocumentRoots(), graph, *node, expected, wanted, edit.expectedRevision)) return false;
    // No allocation is required to retain the persisted revision after Save.
    UpdateAnimationGraphPlaybackAfterEdit(original, graph);
    if (m_animGraph.tree == edit.restoredOwner) m_animGraph.previewRefreshHeld = true;
    edit.applied = true;
    edit.undone = !forward;
    m_hasSavedLevel = true;
    m_sceneDirty = false;
    return true;
}

AeResult Editor::AuthorTraceGraph(const AeGraphAuthorRequest& request, std::uint64_t* token) {
    static std::atomic<std::uint64_t> sequence{0};
    if (request.operation == AE_GRAPH_AUTHOR_CAPTURE) {
        if (m_playModeState == EditorPlayModeState::Edit || m_traceGraphScene.empty() ||
            m_traceGraphScene != m_activeScenePath || m_entityDocumentActive) return AE_ERR_UNSUPPORTED;
        const Scene::Entity owner{request.ownerIndex, request.ownerGeneration};
        const auto source = std::ranges::find(m_traceGraphSources, owner, &TraceGraphSource::liveOwner);
        if (source == m_traceGraphSources.end()) return AE_ERR_NOT_FOUND;
        const auto node = std::ranges::find(source->nodes, request.nodeId, &TraceGraphNodeSource::id);
        if (node == source->nodes.end() || node->externalType != request.typeName) return AE_ERR_NOT_FOUND;
        auto& entities = m_services->GetEntityManager();
        if (!entities.IsAlive(owner) || !entities.HasComponent<Scene::AnimationGraphComponent>(owner)) return AE_ERR_NOT_FOUND;
        const auto& live = entities.GetComponent<Scene::AnimationGraphComponent>(owner).nodes;
        const auto actual = std::ranges::find(live, request.nodeId, &AnimationGraphNode::id);
        if (actual == live.end() || actual->externalType != node->externalType ||
            actual->externalParameters != node->externalParameters) return AE_ERR_BUSY;
        auto edit = std::make_shared<TraceGraphEdit>();
        edit->token = ++sequence;
        edit->scene = m_traceGraphScene;
        edit->path = source->path;
        edit->type = node->externalType;
        edit->nodeId = node->id;
        edit->before = node->externalParameters;
        edit->restorePending = true;
        *token = edit->token;
        m_traceGraphEdit = std::move(edit);
        return AE_OK;
    }
    auto edit = m_traceGraphEdit;
    if (!edit || edit->token != request.token || edit->type != request.typeName) return AE_ERR_NOT_FOUND;
    if (!IsAuthoringCommandAllowed() || m_sceneDirty || m_entityDocumentActive ||
        m_componentPropertyPreview) return AE_ERR_BUSY;
    if (request.operation == AE_GRAPH_AUTHOR_UNDO || request.operation == AE_GRAPH_AUTHOR_REDO) {
        if (!edit->applied) return AE_ERR_NOT_FOUND;
        const bool undo = request.operation == AE_GRAPH_AUTHOR_UNDO;
        auto& history = undo ? m_undoHistory : m_redoHistory;
        if (history.empty()) return AE_ERR_NOT_FOUND;
        const auto* top = std::get_if<TraceGraphHistoryEntry>(&history.back());
        if (!top || top->edit != edit) return AE_ERR_BUSY;
        return (undo ? Undo() : Redo()) ? AE_OK : AE_ERR_FAILED;
    }
    if (request.operation != AE_GRAPH_AUTHOR_APPLY || edit->applied || !request.count ||
        !request.numbers || request.count > AE_GRAPH_AUTHOR_MAX_NUMBERS || edit->scene != m_activeScenePath) return AE_ERR_INVALID_ARGUMENT;
    auto& entities = m_services->GetEntityManager();
    if (!entities.IsAlive(edit->restoredOwner) ||
        !entities.HasComponent<Scene::AnimationGraphComponent>(edit->restoredOwner)) return AE_ERR_NOT_FOUND;
    const auto& graph = entities.GetComponent<Scene::AnimationGraphComponent>(edit->restoredOwner);
    const auto source = std::ranges::find(graph.nodes, edit->nodeId, &AnimationGraphNode::id);
    if (source == graph.nodes.end() || source->externalType != edit->type ||
        source->externalParameters != edit->before) return AE_ERR_BUSY;
    auto candidate = *source;
    const auto fields = Scene::DescribeAnimationExternalNode(candidate);
    std::unordered_set<std::string> names;
    for (std::uint32_t i = 0; i < request.count; ++i) {
        const auto& change = request.numbers[i];
        if (!change.name || !*change.name || !names.emplace(change.name).second ||
            !std::isfinite(change.expected) || !std::isfinite(change.value)) return AE_ERR_INVALID_ARGUMENT;
        const auto f = std::ranges::find(fields, change.name, &Scene::AnimationExternalField::name);
        if (f == fields.end() || f->kind != Scene::AnimationExternalField::Kind::Number ||
            Scene::AnimationExternalNumber(*source, *f) != change.expected ||
            change.value < f->minimum || change.value > f->maximum) return AE_ERR_INVALID_ARGUMENT;
        if (change.value != change.expected && !Scene::SetAnimationExternalSetting(candidate, *f, change.value, {}))
            return AE_ERR_INVALID_ARGUMENT;
    }
    edit->after = std::move(candidate.externalParameters);
    if (edit->after == edit->before || !PersistTraceGraphEdit(*edit, true)) return AE_ERR_FAILED;
    RecordHistory(TraceGraphHistoryEntry{edit});
    return AE_OK;
}

std::vector<Asset::AssetGuid> Editor::GetSequencerClips(const Scene::Entity sequencerEntity) const {
    std::vector<Asset::AssetGuid> clips;
    if (sequencerEntity == Scene::kInvalidEntity) {
        return clips;
    }
    const Scene::IEntityManager& entityManager = m_services->GetEntityManager();
    if (!entityManager.IsAlive(sequencerEntity) ||
        !entityManager.HasComponent<Scene::AnimationSequencerComponent>(sequencerEntity)) {
        return clips;
    }
    const auto& comp = entityManager.GetComponent<Scene::AnimationSequencerComponent>(sequencerEntity);
    if (comp.clip != Asset::AssetGuid{}) {
        clips.push_back(comp.clip);
    }
    for (const Asset::AssetGuid guid : comp.library) {
        if (guid != Asset::AssetGuid{} && std::ranges::find(clips, guid) == clips.end()) {
            clips.push_back(guid);
        }
    }
    if (comp.libraryRef != Asset::AssetGuid{}) {
        const std::filesystem::path libPath = m_services->GetAssetDatabase().Resolve(comp.libraryRef);
        if (!libPath.empty()) {
            Asset::AnimationLibraryAsset libAsset;
            if (Asset::LoadAnimationLibraryAsset(libPath, libAsset)) {
                for (const auto& item : libAsset.entries) {
                    if (item.clip != Asset::AssetGuid{} && std::ranges::find(clips, item.clip) == clips.end()) {
                        clips.push_back(item.clip);
                    }
                }
            }
        }
    }
    return clips;
}

Scene::Entity Editor::ResolveActiveSequencerForGraph(const Scene::Entity treeEntity) const {
    const Scene::IEntityManager& entityManager = m_services->GetEntityManager();
    // 1. Explicitly assigned on the AnimationGraphComponent
    if (treeEntity != Scene::kInvalidEntity && entityManager.IsAlive(treeEntity) &&
        entityManager.HasComponent<Scene::AnimationGraphComponent>(treeEntity)) {
        const auto& graphComp = entityManager.GetComponent<Scene::AnimationGraphComponent>(treeEntity);
        if (graphComp.sequencer != Scene::kInvalidEntity && entityManager.IsAlive(graphComp.sequencer) &&
            entityManager.HasComponent<Scene::AnimationSequencerComponent>(graphComp.sequencer)) {
            return graphComp.sequencer;
        }
    }
    // 2. View state
    if (m_animGraph.sequencer != Scene::kInvalidEntity && entityManager.IsAlive(m_animGraph.sequencer) &&
        entityManager.HasComponent<Scene::AnimationSequencerComponent>(m_animGraph.sequencer)) {
        return m_animGraph.sequencer;
    }
    // 3. Tree entity itself
    if (treeEntity != Scene::kInvalidEntity && entityManager.IsAlive(treeEntity) &&
        entityManager.HasComponent<Scene::AnimationSequencerComponent>(treeEntity)) {
        return treeEntity;
    }
    // 4. Target or parent entity
    if (treeEntity != Scene::kInvalidEntity && entityManager.IsAlive(treeEntity)) {
        if (entityManager.HasComponent<Scene::AnimationDriverComponent>(treeEntity)) {
            const auto target = entityManager.GetComponent<Scene::AnimationDriverComponent>(treeEntity).target;
            if (target != Scene::kInvalidEntity && entityManager.IsAlive(target) &&
                entityManager.HasComponent<Scene::AnimationSequencerComponent>(target)) {
                return target;
            }
        }
        if (entityManager.HasComponent<Scene::HierarchyComponent>(treeEntity)) {
            const auto parent = entityManager.GetComponent<Scene::HierarchyComponent>(treeEntity).parent;
            if (parent != Scene::kInvalidEntity && entityManager.IsAlive(parent) &&
                entityManager.HasComponent<Scene::AnimationSequencerComponent>(parent)) {
                return parent;
            }
        }
    }
    // 5. Timeline player
    if (m_timeline.player != Scene::kInvalidEntity && entityManager.IsAlive(m_timeline.player) &&
        entityManager.HasComponent<Scene::AnimationSequencerComponent>(m_timeline.player)) {
        return m_timeline.player;
    }
    return Scene::kInvalidEntity;
}


Editor::AnimationGraphPanelView Editor::SyncAnimationGraphView() {
    AnimationGraphPanelView out;
    Scene::IEntityManager& entityManager = m_services->GetEntityManager();
    AnimationGraphViewState& view = m_animGraph;
    const auto isTree = [&entityManager](const Scene::Entity entity) {
        return entity != Scene::kInvalidEntity && entityManager.IsAlive(entity) &&
               entityManager.HasComponent<Scene::AnimationGraphComponent>(entity);
    };
    for (const Scene::Entity object : CollectEntityEditorObjects()) {
        if (isTree(object)) {
            out.graphs.push_back(object);
        }
    }
    // The tree to show: the selected one, else the one shown last, else the entity's first.
    Scene::Entity tree = Scene::kInvalidEntity;
    if (std::ranges::find(out.graphs, m_selectedEntity) != out.graphs.end()) {
        tree = m_selectedEntity;
    } else if (std::ranges::find(out.graphs, view.tree) != out.graphs.end()) {
        tree = view.tree;
    } else if (!out.graphs.empty()) {
        tree = out.graphs.front();
    }
    if (tree != view.tree) {
        StopAnimationGraphPreview();
        const bool previewing = view.previewing;
        const bool paused = view.previewPaused;
        const float rate = view.previewRate;
        auto clips = std::move(view.clips);
        auto clipRetryAfter = std::move(view.clipRetryAfter);
        const EditorLoadSessionId loadSession = view.loadSession;
        view = AnimationGraphViewState{};
        view.loadSession = loadSession;
        view.tree = tree;
        if (isTree(tree)) {
            view.sequencer = entityManager.GetComponent<Scene::AnimationGraphComponent>(tree).sequencer;
        }
        view.previewing = previewing;
        view.previewPaused = paused;
        view.previewRate = rate;
        view.clips = std::move(clips);
        view.clipRetryAfter = std::move(clipRetryAfter);
    }
    out.tree = tree;
    if (tree == Scene::kInvalidEntity) {
        return out;
    }
    // The skeleton the tree runs on: the driver's target, else the tree's parent, else the active
    // sequencer's target or the sequencer itself, searched down.
    const Scene::AnimationDriverComponent driver = entityManager.HasComponent<Scene::AnimationDriverComponent>(tree)
                                                        ? entityManager.GetComponent<Scene::AnimationDriverComponent>(tree)
                                                        : Scene::AnimationDriverComponent{};
    Scene::Entity root = driver.target;
    if (root == Scene::kInvalidEntity || !entityManager.IsAlive(root)) {
        root = entityManager.HasComponent<Scene::HierarchyComponent>(tree)
                   ? entityManager.GetComponent<Scene::HierarchyComponent>(tree).parent
                   : Scene::kInvalidEntity;
    }
    if (root == Scene::kInvalidEntity || !entityManager.IsAlive(root)) {
        const Scene::Entity active = ResolveActiveSequencerForGraph(tree);
        if (active != Scene::kInvalidEntity && entityManager.IsAlive(active)) {
            if (entityManager.HasComponent<Scene::AnimationDriverComponent>(active)) {
                root = entityManager.GetComponent<Scene::AnimationDriverComponent>(active).target;
            }
            if (root == Scene::kInvalidEntity || !entityManager.IsAlive(root)) {
                root = active;
            }
        }
    }
    std::vector<Scene::Entity> queue;
    if (root != Scene::kInvalidEntity && entityManager.IsAlive(root)) {
        queue.push_back(root);
    }
    Scene::ISceneGraph& sceneGraph = m_services->GetSceneGraph();
    for (std::size_t next = 0U; next < queue.size() && next < 4096U; ++next) {
        if (entityManager.HasComponent<Scene::Skeleton3DComponent>(queue[next])) {
            out.skeleton = queue[next];
            break;
        }
        const std::vector<Scene::Entity> children = sceneGraph.GetChildren(entityManager, queue[next]);
        queue.insert(queue.end(), children.begin(), children.end());
    }
    return out;
}

const Asset::AnimationClipAsset* Editor::AnimationGraphPreviewClip(const Asset::AssetGuid guid) {
    if (guid == Asset::AssetGuid{}) {
        return nullptr;
    }
    auto found = m_animGraph.clips.find(guid.value);
    if (found != m_animGraph.clips.end()) {
        if (found->second) return found->second.get();
        const auto retry = m_animGraph.clipRetryAfter.find(guid.value);
        if (retry == m_animGraph.clipRetryAfter.end() || std::chrono::steady_clock::now() < retry->second)
            return nullptr; // still loading, or a bounded pause after failure
        m_animGraph.clipRetryAfter.erase(retry);
        m_animGraph.clips.erase(found);
    }

    // Insert the placeholder before submitting so repeated preview steps cannot queue duplicates.
    const auto [entry, inserted] = m_animGraph.clips.emplace(guid.value, nullptr);
    if (!inserted) {
        return entry->second.get();
    }
    const std::filesystem::path path = m_services->GetAssetDatabase().Resolve(guid);
    if (path.empty()) {
        m_animGraph.status = "Could not locate an animation clip used by this graph.";
        m_animGraph.clipRetryAfter[guid.value] = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        return nullptr;
    }

    const auto payload = std::make_shared<AnimationGraphClipLoadPayload>();
    const std::uint64_t clipKey = guid.value;
    const EditorLoadRequestId request = m_loadingManager->Submit(
        m_animGraph.loadSession,
        55,
        [payload, path](const EditorLoadCancellation& cancellation,
                        const EditorLoadProgressReporter& progress) {
            if (cancellation.IsCancellationRequested()) {
                return;
            }
            progress.Report(EditorLoadStage::Reading, 0.15F, "Reading Animation Graph clip");
            progress.Report(EditorLoadStage::Processing, 0.55F, "Parsing Animation Graph clip");
            payload->loaded = Asset::LoadAnimationClipAsset(path, payload->clip);
            if (cancellation.IsCancellationRequested()) {
                return;
            }
            if (!payload->loaded) {
                throw std::runtime_error("The Animation Graph clip could not be read.");
            }
            progress.Report(EditorLoadStage::Finalizing, 0.95F, "Finalizing Animation Graph clip");
        },
        [this, payload, clipKey](const EditorLoadResult& result) {
            const auto current = m_animGraph.clips.find(clipKey);
            if (current == m_animGraph.clips.end()) {
                return;
            }
            if (!result.succeeded || !payload->loaded) {
                m_animGraph.status = result.error.empty()
                    ? "An Animation Graph clip could not be loaded."
                    : result.error;
                m_animGraph.clipRetryAfter[clipKey] = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                return;
            }
            current->second = std::make_shared<Asset::AnimationClipAsset>(std::move(payload->clip));
            m_animGraph.clipRetryAfter.erase(clipKey);
            m_animGraph.previewRefreshHeld = true;
            m_animGraph.status.clear();
        });
    if (request == 0U) {
        m_animGraph.status = "Could not queue an Animation Graph clip load.";
        m_animGraph.clipRetryAfter[guid.value] = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    }
    return nullptr;
}

void Editor::StepAnimationGraphPreview(const double deltaSeconds) {
    AnimationGraphViewState& view = m_animGraph;
    const AnimationGraphPanelView resolved = SyncAnimationGraphView();
    if (resolved.tree == Scene::kInvalidEntity) {
        return;
    }
    if (!view.previewing || resolved.skeleton == Scene::kInvalidEntity) {
        if (view.previewSkeleton != Scene::kInvalidEntity) {
            StopAnimationGraphPreview();
        }
        return;
    }
    Scene::IEntityManager& entityManager = m_services->GetEntityManager();
    if (view.previewSkeleton != resolved.skeleton) {
        StopAnimationGraphPreview();
        view.previewSkeleton = resolved.skeleton;
    }
    const Scene::AnimationDriverComponent driver = entityManager.HasComponent<Scene::AnimationDriverComponent>(resolved.tree)
                                                        ? entityManager.GetComponent<Scene::AnimationDriverComponent>(resolved.tree)
                                                        : Scene::AnimationDriverComponent{};
    const Scene::AnimationClipResolver clipFor = [this](const Asset::AssetGuid guid) { return AnimationGraphPreviewClip(guid); };
    auto& live = entityManager.GetComponent<Scene::AnimationGraphComponent>(resolved.tree);
    auto& skeleton = entityManager.GetComponent<Scene::Skeleton3DComponent>(resolved.skeleton);
    Scene::AnimationDriverComponent mixer = driver;
    mixer.active = true;
    // Held: only a frame asked for moves it, and then by one sixtieth of a second.
    const float frame = view.previewPaused ? (view.previewStepOnce ? 1.0F / 60.0F : 0.0F)
                                           : std::clamp(static_cast<float>(deltaSeconds), 0.0F, 0.1F) * view.previewRate;
    view.previewStepOnce = false;
    const bool refreshHeld = std::exchange(view.previewRefreshHeld, false) && view.previewPaused;
    if (frame <= 0.0F && !refreshHeld) {
        return;
    }
    const Scene::AnimationSceneGripTargetResolver resolvePrimitive = [this, &entityManager, target = resolved.skeleton](const Scene::Entity prop, const bool preferMesh) {
        return Scene::ResolveAnimationSceneGripTarget(entityManager, target, prop, preferMesh,
            m_services->GetAssetManager(), m_services->GetAssetDatabase());
    };
    Scene::ResolveAnimationGraphObjectTargets(entityManager, resolved.skeleton, live);
    if (frame > 0.0F) {
        static_cast<void>(Scene::StepSkeletalAnimationGraphPreview(
            live, clipFor, frame * driver.speedScale, skeleton, mixer, resolvePrimitive));
        view.previewClock += static_cast<double>(frame);
        RecordAnimationGraphPreview(live);
    } else {
        // An edit while paused still changes the visible pose at the held playhead. Probe a
        // snapshot so zero-time evaluation doesn't consume live triggers or mutate plugin state.
        Scene::AnimationGraphComponent sample = live;
        static_cast<void>(Scene::StepSkeletalAnimationGraphPreview(
            sample, clipFor, 0.0F, skeleton, mixer, resolvePrimitive));
    }
}

} // namespace AE::Editor

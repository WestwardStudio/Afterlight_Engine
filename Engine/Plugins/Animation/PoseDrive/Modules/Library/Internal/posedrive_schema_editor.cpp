// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_schema_editor.h"
#include "posedrive_editor_io.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string_view>
#include <type_traits>
#include <utility>

namespace AE::PoseDrive {
namespace {
constexpr std::array<ChannelKind, 15> Kinds{
    ChannelKind::JointPosition, ChannelKind::JointVelocity, ChannelKind::RootVelocity, ChannelKind::TrajectoryPosition,
    ChannelKind::TrajectoryFacing, ChannelKind::FacingAngle, ChannelKind::ClipTime, ChannelKind::JointDistance,
    ChannelKind::JointRotation, ChannelKind::JointAcceleration, ChannelKind::AngularVelocity, ChannelKind::FootContact,
    ChannelKind::GaitPhase, ChannelKind::TimeToMarker, ChannelKind::CurveValue};
std::string Trim(std::string_view s) {
    std::size_t a=0,b=s.size(); while(a<b&&std::isspace(static_cast<unsigned char>(s[a])))++a;
    while(b>a&&std::isspace(static_cast<unsigned char>(s[b-1])))--b; return std::string(s.substr(a,b-a));
}
std::vector<std::string> Split(std::string_view s) {
    std::vector<std::string> v; std::size_t a=0;
    while(a<=s.size()){auto b=s.find(',',a);if(b==s.npos)b=s.size();auto x=Trim(s.substr(a,b-a));if(!x.empty())v.push_back(x);if(b==s.size())break;a=b+1;}return v;
}
bool Number(std::string_view s,float& out){auto t=Trim(s);if(t.empty())return false;char* e=nullptr;float v=std::strtof(t.c_str(),&e);if(e!=t.c_str()+t.size()||!std::isfinite(v))return false;out=v;return true;}
std::string F(float v){char b[32];std::snprintf(b,sizeof(b),"%g",static_cast<double>(v));return b;}
std::string Join(const std::vector<std::string>& v){std::string s;for(const auto& x:v)s+=(s.empty()?"":", ")+x;return s;}
std::string Offsets(const std::vector<float>& v){std::string s;for(float x:v)s+=(s.empty()?"":", ")+F(x);return s;}
ae::Widget Label(const std::string& s){auto w=ae::Label(s);w.Font("small").Color("dim");return w;}
ae::Slot Center(){return ae::Slot::Aligned(AE_ALIGN_START,AE_ALIGN_CENTER);}
ae::Widget Row(const std::string& name,const ae::Widget& field){auto r=ae::HBox(8);auto l=ae::Label(name);l.FixedWidth(110).Color("dim");r.Add(l,Center());r.Add(field,ae::Slot::Fill().Stretch(1));return r;}
template<class Fn>
[[nodiscard]] auto Guard(const std::weak_ptr<SchemaEditor>& weak, Fn fn) {
    return [weak, fn = std::move(fn)](auto&&... args) {
        using Result = std::invoke_result_t<const Fn&, SchemaEditor&, decltype(args)&...>;
        if (const std::shared_ptr<SchemaEditor> editor = weak.lock()) {
            return fn(*editor, args...);
        }
        if constexpr (!std::is_void_v<Result>) return Result{};
    };
}
struct OpenWindow{std::shared_ptr<SchemaEditor> editor;ae::Window window;};
std::map<std::string,OpenWindow>& Windows(){static std::map<std::string,OpenWindow> v;return v;}
std::vector<std::shared_ptr<SchemaEditor>>& Closed(){static std::vector<std::shared_ptr<SchemaEditor>> v;return v;}
void Close(const std::string& path){auto i=Windows().find(path);if(i==Windows().end())return;i->second.window.Close();Closed().push_back(std::move(i->second.editor));Windows().erase(i);}
} // namespace

SchemaEditor::SchemaEditor(std::string path):m_path(std::move(path)),m_document(MakeEditorIo()){}
bool SchemaEditor::Start(){auto r=m_document.Open(PathFromUtf8(m_path));if(!r.IsOk()){m_error=r.message;return false;}return true;}
ae::Widget SchemaEditor::Toolbar(){auto toolbar=BuildToolbar();m_shownRevision=0U;Refresh();return toolbar;}
ae::Widget SchemaEditor::Body(bool withToolbar){
    auto root=ae::VBox();if(withToolbar){auto p=ae::Panel();p.Add(BuildToolbar());root.Add(p);}
    auto split=ae::SplitH();auto left=ae::VBox(8);left.Padding(10);left.Add(ae::Label("Pose Schema").Font("semibold"));
    auto settings=ae::Button("Edit Schema Settings","settings");auto weak=weak_from_this();settings.OnClick(Guard(weak,[](SchemaEditor& s){s.EditSettings();}));left.Add(settings);
    m_summary=Label("");left.Add(m_summary);left.Add(Label("A shared schema controls the feature layout used by linked Pose Databases."));
    split.Add(ae::Panel().Add(left),ae::Slot::Pane(260,220));
    auto right=ae::SplitV();right.Add(ae::Panel().Add(BuildChannels()),ae::Slot::Pane(0,320).Stretch(1));right.Add(ae::Panel().Add(BuildGroups()),ae::Slot::Pane(180,140));split.Add(right,ae::Slot::Pane(0,520).Stretch(1));root.Add(split,ae::Slot::Fill());
    m_status=Label("");root.Add(m_status);Refresh();return root;
}
ae::Widget SchemaEditor::BuildToolbar(){
    auto row=ae::HBox(4);row.Padding(4);auto weak=weak_from_this();
    m_save=ae::ToolButton("save","Save Pose Schema","Save");m_save.OnClick(Guard(weak,[](SchemaEditor& s){s.Save();}));row.Add(m_save,Center());
    m_undo=ae::ToolButton("undo","Undo");m_undo.OnClick(Guard(weak,[](SchemaEditor& s){if(s.m_document.Undo())s.Changed();}));row.Add(m_undo,Center());
    m_redo=ae::ToolButton("redo","Redo");m_redo.OnClick(Guard(weak,[](SchemaEditor& s){if(s.m_document.Redo())s.Changed();}));row.Add(m_redo,Center());
    row.Add(Label("Reusable feature schema"),Center());return row;
}
ae::Widget SchemaEditor::BuildChannels(){
    auto col=ae::VBox(4);col.Padding(8);auto head=ae::HBox(4);head.Add(ae::Label("Feature Channels").Font("semibold"),ae::Slot::Aligned(AE_ALIGN_FILL,AE_ALIGN_CENTER).Stretch(1));
    auto add=ae::ToolButton("plus","Add feature channel","Add");auto weak=weak_from_this();add.OnClick(Guard(weak,[](SchemaEditor& s){s.EditChannel(-1);}));head.Add(add,Center());col.Add(head);
    m_channels.Columns({{"id","Id",130,60,AE_ALIGN_START},{"kind","Feature",150,70,AE_ALIGN_START},{"joint","Joint",120,60,AE_ALIGN_START},{"offsets","Offsets",110,60,AE_ALIGN_START},{"weight","Weight",70,45,AE_ALIGN_START}});
    m_channels.Cells(Guard(weak,[](SchemaEditor& s,int row,int column)->std::string{const auto& v=s.m_document.Schema().channels;if(row<0||row>=static_cast<int>(v.size()))return{};const auto& c=v[static_cast<std::size_t>(row)];switch(column){case 0:return c.id;case 1:return std::string(ChannelKindName(c.kind));case 2:return c.joint;case 3:return Offsets(c.offsetsSeconds);default:return F(c.weight);}}));
    m_channels.OnActivate(Guard(weak,[](SchemaEditor& s,const ae::Event& e){s.EditChannel(e.row);}));
    m_channels.OnContext(Guard(weak,[](SchemaEditor& s,const ae::Event& e){const int row=e.row;std::vector<ae::MenuItem> items{
        ae::MenuItem::Item("Edit...",[w=s.weak_from_this(),row]{if(auto p=w.lock())p->EditChannel(row);},"","settings"),
        ae::MenuItem::Item("Remove",[w=s.weak_from_this(),row]{if(auto p=w.lock())p->RemoveChannel(row);},"","trash")};ae::ShowMenu(items,e.x,e.y);}));
    col.Add(m_channels,ae::Slot::Fill());return col;
}
ae::Widget SchemaEditor::BuildGroups(){
    auto col=ae::VBox(4);col.Padding(8);auto head=ae::HBox(4);head.Add(ae::Label("Channel Groups").Font("semibold"),ae::Slot::Aligned(AE_ALIGN_FILL,AE_ALIGN_CENTER).Stretch(1));
    auto add=ae::ToolButton("plus","Add channel group","Add");auto weak=weak_from_this();add.OnClick(Guard(weak,[](SchemaEditor& s){s.EditGroup(-1);}));head.Add(add,Center());col.Add(head);
    m_groups.Columns({{"id","Id",120,60,AE_ALIGN_START},{"weight","Weight",70,45,AE_ALIGN_START},{"channels","Channels",260,80,AE_ALIGN_START}});
    m_groups.Cells(Guard(weak,[](SchemaEditor& s,int row,int column)->std::string{const auto& v=s.m_document.Schema().groups;if(row<0||row>=static_cast<int>(v.size()))return{};const auto& g=v[static_cast<std::size_t>(row)];if(column==0)return g.id;if(column==1)return F(g.weight);return Join(g.channels);}));
    m_groups.OnActivate(Guard(weak,[](SchemaEditor& s,const ae::Event& e){s.EditGroup(e.row);}));
    m_groups.OnContext(Guard(weak,[](SchemaEditor& s,const ae::Event& e){int row=e.row;std::vector<ae::MenuItem> items{ae::MenuItem::Item("Edit...",[w=s.weak_from_this(),row]{if(auto p=w.lock())p->EditGroup(row);},"","settings"),ae::MenuItem::Item("Remove",[w=s.weak_from_this(),row]{if(auto p=w.lock())p->RemoveGroup(row);},"","trash")};ae::ShowMenu(items,e.x,e.y);}));
    col.Add(m_groups,ae::Slot::Fill());return col;
}
void SchemaEditor::EditSettings(){
    const auto schema=m_document.Schema();const auto id=ae::TextInput(schema.id,"Schema id");const auto rate=ae::TextInput(F(schema.sampleRate),"Samples per second");
    const auto root=ae::TextInput(schema.rootJoint,"Root joint");const auto axis=ae::TextInput(F(schema.forwardAxis.x)+", "+F(schema.forwardAxis.y)+", "+F(schema.forwardAxis.z),"X, Y, Z");
    const auto tags=ae::TextInput(Join(schema.tags),"Comma-separated tags");auto form=ae::VBox(6);form.Padding(8);
    form.Add(Row("Id",id));form.Add(Row("Sample rate",rate));form.Add(Row("Root joint",root));form.Add(Row("Forward axis",axis));form.Add(Row("Tags",tags));
    auto weak=weak_from_this();ae::ShowDialog("Schema Settings",form,{{"Cancel",false,{}},{"Apply",true,Guard(weak,[id,rate,root,axis,tags](SchemaEditor& s){
        float hz=0,x=0,y=0,z=0;auto a=Split(axis.GetText());if(!Number(rate.GetText(),hz)||a.size()!=3||!Number(a[0],x)||!Number(a[1],y)||!Number(a[2],z)){s.SetStatus("Invalid sample rate or forward axis.",true);return;}
        s.m_document.Edit([&](PoseSchema& p){p.id=Trim(id.GetText());p.sampleRate=hz;p.rootJoint=Trim(root.GetText());p.forwardAxis=Math::Vector3{x,y,z};p.tags=Split(tags.GetText());});s.Changed();
    })}});
}
void SchemaEditor::EditChannel(int row){
    const auto& all=m_document.Schema().channels;const bool fresh=row<0||row>=static_cast<int>(all.size());FeatureChannel old;if(fresh)old.id="channel"+std::to_string(all.size()+1);else old=all[static_cast<std::size_t>(row)];
    std::vector<std::string> names;int selected=0;for(std::size_t i=0;i<Kinds.size();++i){names.emplace_back(ChannelKindName(Kinds[i]));if(Kinds[i]==old.kind)selected=static_cast<int>(i);}
    const auto id=ae::TextInput(old.id,"Unique id");const auto kind=ae::Combo(names,selected);const auto joint=ae::TextInput(old.joint,"Joint");const auto other=ae::TextInput(old.otherJoint,"Second joint");
    const auto offsets=ae::TextInput(Offsets(old.offsetsSeconds),"Offsets in seconds");const auto weight=ae::TextInput(F(old.weight),"Weight");const auto height=ae::TextInput(F(old.height),"Foot contact height");
    const auto signal = ae::TextInput(old.signal, "Marker or curve");
    const auto horizon = ae::TextInput(F(old.horizon), "Marker horizon");
    constexpr std::array<std::uint32_t, 5> alignments{1U, 2U, 4U, 8U, 16U};
    const auto oldAlignment = std::ranges::find(alignments, old.alignTo);
    const int alignmentIndex = oldAlignment == alignments.end() ? 0 : static_cast<int>(oldAlignment - alignments.begin());
    const auto align = ae::Combo({"1", "2", "4", "8", "16"}, alignmentIndex);
    auto form=ae::VBox(5);form.Padding(8);form.Add(Row("Id",id));form.Add(Row("Kind",kind));form.Add(Row("Joint",joint));form.Add(Row("Other joint",other));form.Add(Row("Offsets",offsets));form.Add(Row("Weight",weight));form.Add(Row("Height",height));form.Add(Row("Signal",signal));form.Add(Row("Horizon",horizon));form.Add(Row("Align",align));
    const auto weak = weak_from_this();
    ae::ShowDialog(fresh ? "Add Feature Channel" : "Edit Feature Channel", form,
                   {{"Cancel", false, {}},
                    {fresh ? "Add" : "Apply", true,
                     Guard(weak, [row, fresh, id, kind, joint, other, offsets, weight, height, signal, horizon,
                                  align, alignments](SchemaEditor& s) {
                         FeatureChannel c;
                         c.id = Trim(id.GetText());
                         c.kind = Kinds[static_cast<std::size_t>(
                             std::clamp(kind.SelectedIndex(), 0, static_cast<int>(Kinds.size() - 1U)))];
                         if (ChannelKindUsesJoint(c.kind)) {
                             c.joint = Trim(joint.GetText());
                         }
                         if (ChannelKindUsesOtherJoint(c.kind)) {
                             c.otherJoint = Trim(other.GetText());
                         }
                         if (ChannelKindUsesSignal(c.kind)) {
                             c.signal = Trim(signal.GetText());
                         }
                         if (!Number(weight.GetText(), c.weight) ||
                             (c.kind == ChannelKind::FootContact && !Number(height.GetText(), c.height)) ||
                             (c.kind == ChannelKind::TimeToMarker && !Number(horizon.GetText(), c.horizon))) {
                             s.SetStatus("Channel weight, foot height and marker horizon must be numbers when used.", true);
                             return;
                         }
                         const int alignment = align.SelectedIndex();
                         if (alignment < 0 || static_cast<std::size_t>(alignment) >= alignments.size()) {
                             s.SetStatus("Pick a channel alignment.", true);
                             return;
                         }
                         c.alignTo = alignments[static_cast<std::size_t>(alignment)];
                         // The field replaces the authored list; a fresh channel starts with one zero offset.
                         c.offsetsSeconds.clear();
                         for (const auto& item : Split(offsets.GetText())) {
                             float value = 0.0F;
                             if (!Number(item, value)) {
                                 s.SetStatus("Invalid channel offset.", true);
                                 return;
                             }
                             c.offsetsSeconds.push_back(value);
                         }
                         if (c.offsetsSeconds.empty()) {
                             c.offsetsSeconds.push_back(0.0F);
                         }
                         s.m_document.Edit([&](PoseSchema& p) {
                             if (fresh) {
                                 p.channels.push_back(c);
                             } else if (row >= 0 && row < static_cast<int>(p.channels.size())) {
                                 p.channels[static_cast<std::size_t>(row)] = c;
                             }
                         });
                         s.SetStatus("", false);
                         s.Changed();
                     })}});
}
void SchemaEditor::RemoveChannel(int row){if(row<0||row>=static_cast<int>(m_document.Schema().channels.size()))return;m_document.Edit([row](PoseSchema& p){const auto id=p.channels[static_cast<std::size_t>(row)].id;p.channels.erase(p.channels.begin()+row);for(auto& g:p.groups)std::erase(g.channels,id);std::erase_if(p.groups,[](const ChannelGroup& g){return g.channels.empty();});});Changed();}
void SchemaEditor::EditGroup(int row){
    const auto& groups=m_document.Schema().groups;const bool fresh=row<0||row>=static_cast<int>(groups.size());ChannelGroup old;if(fresh)old.id="group"+std::to_string(groups.size()+1);else old=groups[static_cast<std::size_t>(row)];
    const auto id=ae::TextInput(old.id,"Unique group id");const auto weight=ae::TextInput(F(old.weight),"Group weight");const auto channels=ae::TextInput(Join(old.channels),"Comma-separated channel ids");
    auto form=ae::VBox(6);form.Padding(8);form.Add(Row("Id",id));form.Add(Row("Weight",weight));form.Add(Row("Channels",channels));auto weak=weak_from_this();
    ae::ShowDialog(fresh?"Add Channel Group":"Edit Channel Group",form,{{"Cancel",false,{}},{fresh?"Add":"Apply",true,Guard(weak,[row,fresh,id,weight,channels](SchemaEditor& s){
        ChannelGroup g;g.id=Trim(id.GetText());if(!Number(weight.GetText(),g.weight)){s.SetStatus("Invalid group weight.",true);return;}g.channels=Split(channels.GetText());
        s.m_document.Edit([&](PoseSchema& p){if(fresh)p.groups.push_back(g);else if(row>=0&&row<static_cast<int>(p.groups.size()))p.groups[static_cast<std::size_t>(row)]=g;});s.Changed();
    })}});
}
void SchemaEditor::RemoveGroup(int row){if(row<0||row>=static_cast<int>(m_document.Schema().groups.size()))return;m_document.Edit([row](PoseSchema& p){p.groups.erase(p.groups.begin()+row);});Changed();}
void SchemaEditor::Refresh(){if(m_shownRevision==m_revision)return;m_shownRevision=m_revision;const auto& p=m_document.Schema();m_channels.Rows(static_cast<int>(p.channels.size())).Refresh();m_groups.Rows(static_cast<int>(p.groups.size())).Refresh();const auto& v=m_document.Validation();m_summary.Text("Id: "+p.id+"  |  "+F(p.sampleRate)+" Hz  |  Root: "+p.rootJoint+"  |  "+std::to_string(p.channels.size())+" channels  |  "+std::to_string(p.groups.size())+" groups  |  "+(v.IsValid()?"Valid":v.field+": "+v.message));m_save.Enabled(m_document.IsDirty());m_undo.Enabled(m_document.CanUndo());m_redo.Enabled(m_document.CanRedo());}
void SchemaEditor::Frame(){Refresh();if(m_document.IsDirty()!=m_shownDirty){m_shownDirty=m_document.IsDirty();if(m_onDirty)m_onDirty(m_shownDirty);}}
void SchemaEditor::Changed(){++m_revision;Refresh();if(m_document.IsDirty()!=m_shownDirty){m_shownDirty=m_document.IsDirty();if(m_onDirty)m_onDirty(m_shownDirty);}}
void SchemaEditor::SetStatus(const std::string& text,bool error){if(m_status)m_status.Text(text).Color(error?"error":"dim");}
void SchemaEditor::Save(){const auto r=m_document.Save();SetStatus(r.IsOk()?"Schema saved.":r.message,!r.IsOk());Changed();}
std::vector<ae::MenuItem> SchemaEditor::Menus(){auto w=weak_from_this();return{ae::MenuItem::Submenu("File",{ae::MenuItem::Item("Save",Guard(w,[](SchemaEditor& s){s.Save();}),"Ctrl+S","save")}),ae::MenuItem::Submenu("Edit",{ae::MenuItem::Item("Undo",Guard(w,[](SchemaEditor& s){if(s.m_document.Undo())s.Changed();}),"Ctrl+Z","undo"),ae::MenuItem::Item("Redo",Guard(w,[](SchemaEditor& s){if(s.m_document.Redo())s.Changed();}),"Ctrl+Y","redo")})};}
void SchemaEditor::RequestClose(std::function<void()> closed){if(!Dirty()){if(closed)closed();return;}if(m_closeAsked)return;m_closeAsked=true;auto w=weak_from_this();ae::ShowDialog("Unsaved Schema",Label("Save changes before closing?"),{{"Cancel",false,Guard(w,[](SchemaEditor& s){s.m_closeAsked=false;})},{"Discard",true,Guard(w,[closed](SchemaEditor& s){s.m_closeAsked=false;if(closed)closed();})},{"Save",true,Guard(w,[closed](SchemaEditor& s){s.m_closeAsked=false;s.Save();if(!s.Dirty()&&closed)closed();})}});}
bool OpenSchemaInWindow(const std::string& path){if(auto i=Windows().find(path);i!=Windows().end()){i->second.window.Focus();return true;}Closed().clear();auto e=std::make_shared<SchemaEditor>(path);if(!e->Start()){ae::Plugin::Log(AE_LOG_ERROR,"PoseDrive",e->Error());return false;}ae::WindowSpec s;s.title="Pose Schema - "+PathToUtf8(PathFromUtf8(path).filename());s.tabName=PathToUtf8(PathFromUtf8(path).stem());s.icon="pose_database";s.width=1180;s.height=760;s.body=e->Body(false);s.toolbar=e->Toolbar();s.menus=e->Menus();std::weak_ptr<SchemaEditor>w=e;s.onFrame=[w]{if(auto p=w.lock())p->Frame();};s.onCloseRequested=[w,path]{if(auto p=w.lock())p->RequestClose([path]{Close(path);});};auto window=ae::Window::Open(std::move(s));if(!window)return false;e->OnDirtyChanged([w,path](bool dirty){if(w.lock()){auto i=Windows().find(path);if(i!=Windows().end())i->second.window.SetDirty(dirty);}});Windows()[path]={std::move(e),window};window.Focus();return true;}
void ShutdownSchemaEditor(){for(auto& [path,w]:Windows())w.window.Close();Windows().clear();Closed().clear();}
} // namespace AE::PoseDrive

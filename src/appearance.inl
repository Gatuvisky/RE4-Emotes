// All surfaces and transitions are drawn by the existing ImGui DX9 backend.
float Approach(float current,float target) {
    return current+(target-current)*(1.f-expf(-19.f*ImGui::GetIO().DeltaTime));
}
ImU32 Surface(float t,float alpha=1.f) {
    return ImGui::GetColorU32(ImVec4(.105f+.055f*t,.14f+.22f*t,.175f+.29f*t,alpha));
}
void ApplyAppearance() {
    ImGuiStyle& st=ImGui::GetStyle();
    st.WindowRounding=21; st.ChildRounding=15; st.FrameRounding=10;
    st.GrabRounding=9; st.ScrollbarRounding=9; st.ScrollbarSize=7;
    st.ChildBorderSize=0; st.WindowBorderSize=1; st.FrameBorderSize=0;
    st.WindowPadding=ImVec2(18,16); st.FramePadding=ImVec2(12,7);
    st.ItemSpacing=ImVec2(9,7);
    auto* c=st.Colors;
    c[ImGuiCol_WindowBg]=ImVec4(.045f,.067f,.09f,.96f);
    c[ImGuiCol_ChildBg]=ImVec4(.085f,.115f,.146f,.91f);
    c[ImGuiCol_Border]=ImVec4(.47f,.66f,.76f,.22f);
    c[ImGuiCol_FrameBg]=c[ImGuiCol_Button]=ImVec4(.14f,.19f,.235f,.94f);
    c[ImGuiCol_HeaderHovered]=c[ImGuiCol_ButtonHovered]=c[ImGuiCol_FrameBgHovered]=ImVec4(.15f,.34f,.43f,1);
    c[ImGuiCol_ButtonActive]=c[ImGuiCol_FrameBgActive]=ImVec4(.18f,.43f,.54f,1);
    c[ImGuiCol_Text]=ImVec4(.93f,.96f,.98f,1);
    c[ImGuiCol_TextDisabled]=ImVec4(.61f,.69f,.74f,1);
    c[ImGuiCol_CheckMark]=c[ImGuiCol_SliderGrab]=ImVec4(.52f,.85f,.94f,1);
}
void Section(const char* title) {
    ImGui::PushFont(nullptr,20); ImGui::TextUnformatted(title); ImGui::PopFont();
}
void CardLabel(const char* text,ImVec2 lo,ImVec2 hi) {
    const char* end=text+strlen(text);
    auto* dl=ImGui::GetWindowDrawList();
    dl->PushClipRect(lo,hi,true);
    dl->AddText(ImVec2(lo.x,(lo.y+hi.y-ImGui::GetTextLineHeight())*.5f),
                ImGui::GetColorU32(ImGuiCol_Text),text,end);
    dl->PopClipRect();
}
bool Card(const char* id,const char* label,bool selected,ImVec2 size,bool doubleClick=false) {
    ImGui::InvisibleButton(id,size);
    bool pressed=ImGui::IsItemClicked();
    if(doubleClick && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) pressed=true;
    const bool hover=ImGui::IsItemHovered();
    auto* store=ImGui::GetStateStorage();
    const auto key=ImGui::GetItemID();
    float mix=Approach(store->GetFloat(key),ImGui::IsItemActive()?1.f:selected?.83f:hover?.5f:0.f);
    store->SetFloat(key,mix);
    const auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
    auto* dl=ImGui::GetWindowDrawList();
    dl->AddRectFilled(a,b,Surface(mix),10);
    if(selected) dl->AddRectFilled(ImVec2(a.x+3,a.y+7),ImVec2(a.x+6,b.y-7),ImGui::GetColorU32(ImGuiCol_CheckMark),2);
    CardLabel(label,ImVec2(a.x+12,a.y),ImVec2(b.x-7,b.y));
    if(hover && ImGui::CalcTextSize(label,nullptr,true).x>b.x-a.x-19) ImGui::SetTooltip("%s",label);
    return UiOption(pressed);
}
bool Switch(const char* label,bool* value) {
    ImGui::PushID(label);
    bool change=ImGui::InvisibleButton("switch",ImVec2(ImGui::GetContentRegionAvail().x,33));
    auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
    if(change) *value=!*value;
    auto key=ImGui::GetItemID(); auto* store=ImGui::GetStateStorage();
    float t=Approach(store->GetFloat(key,*value?1.f:0.f),*value?1.f:0.f);
    store->SetFloat(key,t);
    auto* dl=ImGui::GetWindowDrawList();
    CardLabel(label,a,ImVec2(b.x-55,b.y));
    float cy=(a.y+b.y)*.5f;
    dl->AddRectFilled(ImVec2(b.x-46,cy-10),ImVec2(b.x-5,cy+10),Surface(t,1),10);
    dl->AddCircleFilled(ImVec2(b.x-36+21*t,cy),7,ImGui::GetColorU32(*value?ImGuiCol_CheckMark:ImGuiCol_TextDisabled),20);
    UiOption(change); ImGui::PopID(); return change;
}
bool Action(const char* label) {
    auto* state=ImGui::GetStateStorage();
    ImGuiID key=ImGui::GetID(label);
    float t=state->GetFloat(key,0);
    ImGui::PushStyleColor(ImGuiCol_Button,Surface(t));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,Surface(.22f+.78f*t));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,Surface(1));
    bool pressed=ImGui::Button(label);
    bool hovered=ImGui::IsItemHovered();
    state->SetFloat(key,pressed?1.f:Approach(t,hovered?.57f:0.f));
    ImGui::PopStyleColor(3);
    return UiOption(pressed);
}

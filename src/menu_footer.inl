// Reserve room for the wrapped credit even on narrower game windows.
void DrawMenuBody(IDirect3DDevice9* dev, bool settings) {
    const char* credit = Tr("Thanks to the RE4 Modding community for sharing your repositories.",
        "Obrigado a toda a comunidade de RE4 Modding por compartilhar seus repositórios.",
        "Gracias a toda la comunidad de RE4 Modding por compartir sus repositorios.");
    const char* label = Tr("My YouTube channel", "Meu canal no YouTube", "Mi canal de YouTube");
    const float width = ImGui::GetContentRegionAvail().x;
    const float buttonWidth = ImGui::CalcTextSize(label).x + 76.f;
    const bool stacked = width < buttonWidth + 180.f;
    const float creditWidth = (std::max)(1.f, stacked ? width : width - buttonWidth - 18.f);
    const float creditHeight = ImGui::CalcTextSize(credit, nullptr, false, creditWidth).y;
    const float gap = ImGui::GetStyle().ItemSpacing.y;
    const float footerHeight = stacked ? creditHeight + gap + 48.f : (std::max)(creditHeight, 48.f);
    const float statusHeight = g_uiStatus[0] ? ImGui::GetTextLineHeightWithSpacing() : 0.f;
    ImGui::BeginChild("conteudo", ImVec2(0, -(footerHeight + statusHeight + gap*2 + 2.f)), ImGuiChildFlags_None);
    if(settings) DrawConfigTab(); else DrawSlotsTab(dev);
    ImGui::EndChild();
    if(g_uiStatus[0]) ImGui::TextDisabled("%s", g_uiStatus);
    ImGui::Separator();
    const auto origin = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    const float creditY = stacked ? origin.y : origin.y + (footerHeight-creditHeight)*.5f;
    draw->AddText(nullptr, 0, ImVec2(origin.x,creditY), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                  credit, nullptr, creditWidth);
    const float buttonY = stacked ? origin.y + creditHeight + gap : origin.y + (footerHeight-48.f)*.5f;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + width - buttonWidth, buttonY));
    bool pressed = UiOption(ImGui::InvisibleButton("##youtube", ImVec2(buttonWidth,48.f)));
    const bool hovered = ImGui::IsItemHovered();
    const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    draw->AddRectFilled(a,b,Surface(hovered ? .6f : .12f),9);
    draw->AddRect(a,b,ImGui::GetColorU32(hovered ? ImGuiCol_CheckMark : ImGuiCol_Border),9);
    if(!channelIcon.checked) {
        channelIcon.checked = true;
        std::wstring dir;
        if(EmoteDir(dir)) LoadIcon(dev,dir + L"interface\\canal.png",channelIcon);
    }
    if(channelIcon.image) {
        draw->AddImageRounded(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(channelIcon.image)),
            ImVec2(a.x+5,a.y+5), ImVec2(a.x+43,a.y+43), ImVec2(0,0), ImVec2(1,1),
            ImGui::GetColorU32(ImVec4(1,1,1,1)),19.f);
    }
    CardLabel(label, ImVec2(a.x+50,a.y), ImVec2(b.x-19,b.y));
    const ImVec2 tip(b.x-9,a.y+20);
    const auto ink = ImGui::GetColorU32(ImGuiCol_Text);
    draw->AddLine(ImVec2(tip.x-7,tip.y+7),tip,ink,1.5f);
    draw->AddLine(ImVec2(tip.x-6,tip.y),tip,ink,1.5f);
    draw->AddLine(tip,ImVec2(tip.x,tip.y+6),ink,1.5f);
    if(hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if(pressed && reinterpret_cast<INT_PTR>(ShellExecuteW(g_hwnd,L"open",
            L"https://www.youtube.com/channel/UCM5cMRUPj4jADjSD706xGpg",nullptr,nullptr,SW_SHOWNORMAL)) <= 32)
        SetStatus(Tr("Could not open the browser.","Não foi possível abrir o navegador.","No se pudo abrir el navegador."));
}

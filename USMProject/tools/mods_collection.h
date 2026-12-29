// NATIVE. Extra rows live outside the profile's fixed-size costume flags.
struct ModsOutfit {
    std::string id,name,hero;
    bool equipped=false;
    std::shared_ptr<const HudImage> preview;    // supplied artwork
    std::shared_ptr<const HudImage> thumbnail{}; // generated, never replaces the rotating view
    bool thumb_attempted=false;
    bool emblem=false;
    std::string preview_key() const { return emblem ? "stock:venom_spider" : "mod:"+id; }
    const HudImage* icon() const { return preview ? preview.get() : thumbnail.get(); }
};
struct CollectorBonus { const char* key; const char* label; };
inline constexpr CollectorBonus kCollectorBonus[]={
    {"STANLEE","Stan Lee"},{"SPIDEY_BIO","Spider-Man"},{"VENOM_BIO","Venom"},
    {"USM_CARNAGE_BIO_V2","Carnage"},{"USM_BEETLE_BIO_V2","Beetle"},{"TIPSTRICKS","Consejos y trucos"},
    {"G4_PRT1OF4","G4"},{"G4_PRT2OF4","G4  2 / 4 (audio PC)"},{"G4_PRT3OF4","G4  3 / 4 (audio PC)"},
    {"G4_PRT4OF4","G4  4 / 4 (audio PC)"},{"X_MEN_TRAILER","X-Men"}
};

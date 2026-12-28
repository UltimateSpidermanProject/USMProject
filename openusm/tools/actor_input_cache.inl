// repeated pieces of the same actor use the exact same TL8 and TL11
// rows. The cache is stack-local to one eager assembly of one actor and
// never survives a model replacement. No key is shared across actor jobs.
struct ActorInputCache {
    using Key = std::tuple<std::wstring,std::size_t,std::uint8_t>;
    using Mesh = openusm::format::DecodedPcMesh;
    std::map<Key,Payload> rows;
    std::map<std::size_t,Mesh> pieces;
    std::shared_ptr<const openusm::mods::Bundle> bundle = openusm::mods::snapshot();
    static constexpr std::size_t limit = 16u*1024u*1024u;
    std::size_t used = 0, reads = 0, hits = 0, decodes = 0, reused = 0;
    const Payload& row(const std::wstring& file,std::size_t index,std::uint8_t kind,Payload& transient) {
        const Key key{file,index,kind};
        if (const auto found = rows.find(key); found != rows.end()) {
            ++hits;
            return found->second;
        }
        ++reads;
        transient = selected_payload(file,index,kind);
        const auto bytes = transient.bytes.capacity();
        if (bytes > limit-used || rows.size() >= 32) return transient;
        used += bytes;
        return rows.emplace(key,std::move(transient)).first->second;
    }
    const Mesh* piece(const Payload& data,const openusm::format::Pcmesh& parsed,std::size_t index,
                      std::optional<Mesh>& transient) {
        if (const auto found = pieces.find(index); found != pieces.end()) {
            ++reused;
            return &found->second;
        }
        ++decodes;
        auto made = openusm::format::decode_pcmesh_mesh(data.view().data,data.view().size,parsed,index);
        if (!made || made->indices.empty()) return nullptr;
        const auto bytes = made->vertices.capacity()*sizeof(openusm::format::DecodedPcMeshVertex)+
            made->indices.capacity()*sizeof(std::uint32_t)+made->sections.capacity()*sizeof(openusm::format::DecodedPcMeshSection);
        if (bytes > limit-used || pieces.size() >= 128) {
            transient.emplace(std::move(*made));
            return &*transient;
        }
        used += bytes;
        return &pieces.emplace(index,std::move(*made)).first->second;
    }
};

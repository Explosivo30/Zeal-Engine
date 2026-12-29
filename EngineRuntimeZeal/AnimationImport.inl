// Private cgltf helpers. Only Animation.cpp owns the cgltf implementation.
namespace
{
std::vector<float> ReadComponents(const cgltf_accessor* source, size_t components)
{
    if (!source || cgltf_num_components(source->type) != components)
        throw std::runtime_error("Invalid animation attribute layout");
    std::vector<float> values(source->count * components);
    if (cgltf_accessor_unpack_floats(source, values.data(), values.size()) != values.size())
        throw std::runtime_error("Incomplete animation data");
    return values;
}

void ReadShapes(SkinnedModelAsset& asset, const cgltf_mesh& mesh, const cgltf_node* node)
{
    const size_t count = mesh.primitives_count ? mesh.primitives[0].targets_count : 0;
    for (size_t i = 0; i < count; ++i)
    {
        const std::string name =
            i < mesh.target_names_count ? mesh.target_names[i] : "Shape " + std::to_string(i + 1);
        asset.shapeNames.push_back(name);
        asset.defaultWeights.push_back(node && i < node->weights_count ? node->weights[i]
                                       : i < mesh.weights_count        ? mesh.weights[i]
                                                                       : 0.f);
    }
}

void ReadDeltas(SkinnedModelAsset& asset, SkinPrimitive& part, const cgltf_primitive& source)
{
    part.deltaOffset = static_cast<uint32_t>(asset.deltas.size());
    part.shapeCount = static_cast<uint32_t>(source.targets_count);
    for (size_t i = 0; i < source.targets_count; ++i)
    {
        const cgltf_morph_target& target = source.targets[i];
        const size_t base = asset.deltas.size();
        asset.deltas.resize(base + part.vertexCount);
        for (size_t j = 0; j < target.attributes_count; ++j)
        {
            const cgltf_attribute& attribute = target.attributes[j];
            if (attribute.type != cgltf_attribute_type_position && attribute.type != cgltf_attribute_type_normal &&
                attribute.type != cgltf_attribute_type_tangent)
                continue;
            if (attribute.data->count != part.vertexCount)
                throw std::runtime_error("Invalid shape vertex count");
            const std::vector<float> data = ReadComponents(attribute.data, 3);
            for (size_t v = 0; v < part.vertexCount; ++v)
            {
                MorphDelta& delta = asset.deltas[base + v];
                glm::vec4 value(glm::make_vec3(data.data() + 3 * v), 0);
                if (attribute.type == cgltf_attribute_type_position)
                    delta.position = value;
                if (attribute.type == cgltf_attribute_type_normal)
                    delta.normal = value;
                if (attribute.type == cgltf_attribute_type_tangent)
                    delta.tangent = value;
            }
        }
    }
}

// glTF cubic data is packed as incoming tangent, value, outgoing tangent per key.
template <class Key, class Decode>
void ReadAnimationKeys(std::vector<Key>& keys, const cgltf_animation_sampler& sampler,
                       const std::vector<float>& times, const std::vector<float>& values, size_t width, size_t offset,
                       Decode decode)
{
    const bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
    const size_t stride = width * (cubic ? 3 : 1);
    if (values.size() != stride * times.size())
        throw std::runtime_error("Invalid animation sampler length");
    keys.resize(times.size());
    for (size_t i = 0; i < times.size(); ++i)
    {
        Key& key = keys[i];
        key.time = times[i];
        const float* start = values.data() + i * stride + offset;
        key.value = decode(start + (cubic ? width : 0));
        if (cubic)
        {
            key.mode = TrackInterpolation::Cubic;
            key.incoming = decode(start);
            key.outgoing = decode(start + width * 2);
        }
        else if (sampler.interpolation == cgltf_interpolation_type_step)
            key.mode = TrackInterpolation::Step;
    }
}
void ReadMorphTracks(AnimationClipAsset& clip, const cgltf_animation_sampler& sampler, size_t first, size_t count)
{
    const std::vector<float> times = ReadComponents(sampler.input, 1);
    const std::vector<float> weights = ReadComponents(sampler.output, 1);
    if (times.empty())
        return;
    clip.duration = std::max(clip.duration, times.back());
    for (size_t i = 0; i < count; ++i)
    {
        MorphChannel& track = clip.morphs.emplace_back();
        track.shape = first + i;
        ReadAnimationKeys(track.keys, sampler, times, weights, count, i, [](const float* v) { return *v; });
    }
}
void ReadBoneTrack(AnimationClipAsset& clip, BoneChannel& channel, const cgltf_animation_channel& source)
{
    const cgltf_animation_sampler& sampler = *source.sampler;
    const std::vector<float> times = ReadComponents(sampler.input, 1);
    if (times.empty())
        return;
    clip.duration = std::max(clip.duration, times.back());
    if (source.target_path == cgltf_animation_path_type_rotation)
    {
        ReadAnimationKeys(channel.rotations, sampler, times, ReadComponents(sampler.output, 4), 4, 0,
                          [](const float* q) { return glm::quat(q[3], q[0], q[1], q[2]); });
    }
    else
    {
        std::vector<Vec3Key>& keys =
            source.target_path == cgltf_animation_path_type_translation ? channel.positions : channel.scales;
        ReadAnimationKeys(keys, sampler, times, ReadComponents(sampler.output, 3), 3, 0,
                          [](const float* v) { return glm::make_vec3(v); });
    }
}

void GenerateSkinTangents(SkinnedModelAsset& asset, const SkinPrimitive& part)
{
    std::vector<glm::vec3> directions(part.vertexCount), bitangents(part.vertexCount);
    for (size_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount; i += 3)
    {
        const SkinnedVertex& a = asset.vertices.at(asset.indices[i]);
        const SkinnedVertex& b = asset.vertices.at(asset.indices[i + 1]);
        const SkinnedVertex& c = asset.vertices.at(asset.indices[i + 2]);
        const glm::vec2 uvB = b.uv - a.uv, uvC = c.uv - a.uv;
        const float det = uvB.x * uvC.y - uvB.y * uvC.x;
        if (std::abs(det) < ZealConstants::Animation::ReachEpsilon)
            continue;
        for (size_t j = i; j < i + 3; ++j)
        {
            const size_t local = asset.indices[j] - part.firstVertex;
            directions.at(local) += ((b.position - a.position) * uvC.y - (c.position - a.position) * uvB.y) / det;
            bitangents.at(local) += ((c.position - a.position) * uvB.x - (b.position - a.position) * uvC.x) / det;
        }
    }
    for (size_t i = 0; i < part.vertexCount; ++i)
    {
        SkinnedVertex& vertex = asset.vertices[part.firstVertex + i];
        const glm::vec3 tangent = directions[i] - vertex.normal * glm::dot(vertex.normal, directions[i]);
        if (glm::length(tangent) > ZealConstants::Animation::ReachEpsilon)
            vertex.tangent = glm::vec4(glm::normalize(tangent),
                                       glm::dot(glm::cross(vertex.normal, tangent), bitangents[i]) < 0 ? -1.f : 1.f);
    }
}
} // namespace

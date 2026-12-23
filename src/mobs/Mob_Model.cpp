//
// Created for OptiCraft mob system.
//
// Парсер .glb/.gltf на cgltf (https://github.com/jkuhlmann/cgltf, лежит
// в external/cgltf/). Здесь же (и только здесь, чтобы не задваивать
// реализацию) объявлен CGLTF_IMPLEMENTATION.

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#ifndef GLM_ENABLE_EXPERIMENTAL
#define GLM_ENABLE_EXPERIMENTAL
#endif
#include "mobs/Mob_Model.h"
#include <cctype>
#include "utils/logging/Logger.h"
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <algorithm>
#include <filesystem>
#include <queue>
#include <mutex>
#include <stdexcept>

namespace {

// Директория файла — нужна, чтобы резолвить относительные пути на внешние
// .bin/текстуры при загрузке "рыхлого" .gltf (для .glb всё встроено, и
// это не используется).
std::string parent_directory(const std::string& path) {
    const std::filesystem::path p(path);
    return p.has_parent_path() ? p.parent_path().string() : ".";
}

std::unique_ptr<Texture> load_texture_from_gltf_image(const cgltf_texture* gltf_texture, const std::string& base_dir) {
    const cgltf_image* image = gltf_texture ? gltf_texture->image : nullptr;
    if (!image) return nullptr;

    // glTF: V идёт СВЕРХУ вниз, поэтому картинку НЕ переворачиваем (для блоков/HUD Texture
    // переворачивает по умолчанию — там V вверх). Фильтр берём из sampler'а файла:
    // magFilter 9728 = NEAREST (пиксель-арт, как у майнкрафтовской свиньи).
    constexpr int k_gl_nearest = 9728;
    const bool nearest = gltf_texture->sampler && gltf_texture->sampler->mag_filter == k_gl_nearest;

    auto texture = std::make_unique<Texture>();

    if (image->buffer_view) {
        // Текстура встроена в .glb — сырые байты PNG/JPEG лежат прямо в буфере.
        const cgltf_buffer_view* view = image->buffer_view;
        const auto* bytes = static_cast<const unsigned char*>(view->buffer->data) + view->offset;
        if (!texture->load_model_from_memory(bytes, static_cast<int>(view->size), nearest)) {
            return nullptr;
        }
        return texture;
    }

    if (image->uri) {
        // Внешний файл (случай "рыхлого" .gltf) — путь относительно самого .gltf.
        std::string uri = image->uri;
        const std::string path = base_dir + "/" + uri;
        if (!texture->load_model_from_file(path, nearest)) {
            return nullptr;
        }
        return texture;
    }

    return nullptr;
}

glm::vec3 read_vec3(const cgltf_accessor* accessor, cgltf_size index) {
    float v[3] = {0.0f, 0.0f, 0.0f};
    cgltf_accessor_read_float(accessor, index, v, 3);
    return {v[0], v[1], v[2]};
}

// glTF хранит кватернионы как (x, y, z, w); glm::quat конструируется как (w, x, y, z).
glm::quat read_quat(const cgltf_accessor* accessor, cgltf_size index) {
    float v[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    cgltf_accessor_read_float(accessor, index, v, 4);
    return {v[3], v[0], v[1], v[2]};
}

// Локальный transform ноды: либо явная матрица (has_matrix), либо TRS.
// Матрица встречается у "технических" нод-обёрток (конвертеры FBX→glTF,
// оси/масштаб) — у joint'ов почти всегда TRS, но на всякий случай
// поддерживаем оба варианта для ЛЮБОЙ ноды, не только костей.
glm::mat4 read_node_local_matrix(const cgltf_node* node) {
    if (node->has_matrix) {
        return glm::make_mat4(node->matrix);
    }
    const glm::vec3 t = node->has_translation ? glm::vec3(node->translation[0], node->translation[1], node->translation[2]) : glm::vec3(0.0f);
    const glm::quat r = node->has_rotation ? glm::quat(node->rotation[3], node->rotation[0], node->rotation[1], node->rotation[2]) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 s = node->has_scale ? glm::vec3(node->scale[0], node->scale[1], node->scale[2]) : glm::vec3(1.0f);
    return glm::translate(glm::mat4(1.0f), t) * glm::mat4_cast(r) * glm::scale(glm::mat4(1.0f), s);
}

// Полная трансформация ВСЕХ предков node (НЕ включая сам node), от
// истинного корня сцены вниз. См. комментарий у Mob_Bone::root_parent_transform.
glm::mat4 compute_ancestor_transform(const cgltf_node* node) {
    std::vector<const cgltf_node*> chain;
    for (const cgltf_node* cur = node->parent; cur; cur = cur->parent) chain.push_back(cur);

    glm::mat4 result(1.0f);
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        result = result * read_node_local_matrix(*it);
    }
    return result;
}

} // namespace

namespace {
struct Model_GL_Owner {
    std::mutex mutex;
    Mob_Model* retired = nullptr;
    uint64_t epoch = 0;
    bool active = false;
};
Model_GL_Owner& model_gl_owner() { static Model_GL_Owner state; return state; }
thread_local uint64_t owner_epoch = 0;
}
std::shared_ptr<Mob_Model> Mob_Model::create() {
    return std::shared_ptr<Mob_Model>(new Mob_Model, &Mob_Model::retire);
}
uint64_t Mob_Model::gl_owner_epoch() noexcept { return owner_epoch; }
void Mob_Model::open_gl_owner() {
    auto& state = model_gl_owner();
    std::lock_guard lock(state.mutex);
    if (state.active) throw std::logic_error("Mob model GL owner already active");
    owner_epoch = ++state.epoch;
    state.active = true;
}
void Mob_Model::abandon_gl() noexcept {
    m_vao = m_vbo = m_ebo = 0;
    m_gl_ready = false;
    m_gl_epoch = 0;
    for (auto& [_, texture] : m_textures) texture->abandon_model_gl();
}
void Mob_Model::retire(Mob_Model* model) noexcept {
    if (!model->m_gl_epoch) { delete model; return; }
    auto& state = model_gl_owner();
    {
        std::lock_guard lock(state.mutex);
        if (state.active && state.epoch == model->m_gl_epoch) {
            model->m_retired_next = state.retired;
            state.retired = model;
            return;
        }
    }
    // The old context was destroyed (or is being destroyed); its names must
    // never be deleted against a new context. Context destruction reclaims them.
    model->abandon_gl();
    delete model;
}
void Mob_Model::drain_gl_retired() {
    if (!owner_epoch) return;
    auto& state = model_gl_owner();
    Mob_Model* list;
    {
        std::lock_guard lock(state.mutex);
        list = state.retired;
        state.retired = nullptr;
    }
    while (list) { auto* next = list->m_retired_next; delete list; list = next; }
}
void Mob_Model::close_gl_owner() {
    if (!owner_epoch) return;
    auto& state = model_gl_owner();
    Mob_Model* list;
    {
        std::lock_guard lock(state.mutex);
        state.active = false;
        list = state.retired;
        state.retired = nullptr;
    }
    while (list) { auto* next = list->m_retired_next; delete list; list = next; }
    owner_epoch = 0;
}
bool Mob_Model::ensure_gl_uploaded() const {
    if (!owner_epoch || !m_is_loaded) return false;
    if (m_gl_epoch && m_gl_epoch != owner_epoch) return false;
    if (m_gl_ready) return true;
    m_gl_epoch = owner_epoch;
    if (!m_vao || !m_vbo || !m_ebo) {
        if (m_vao) glDeleteVertexArrays(1, &m_vao);
        if (m_vbo) glDeleteBuffers(1, &m_vbo);
        if (m_ebo) glDeleteBuffers(1, &m_ebo);
        m_vao = m_vbo = m_ebo = 0;
        upload_mesh(m_cpu_vertices, m_cpu_indices);
    }
    if (!m_vao || !m_vbo || !m_ebo) return false;
    for (const auto& [_, texture] : m_textures)
        if (!texture->upload_model_to_opengl()) return false;
    m_gl_ready = true;
    return true;
}

Mob_Model::~Mob_Model() {
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    if (m_vbo) glDeleteBuffers(1, &m_vbo);
    if (m_ebo) glDeleteBuffers(1, &m_ebo);
}

const Animation_Clip* Mob_Model::find_animation(const std::string& name) const {
    const auto it = m_animations.find(name);
    return it != m_animations.end() ? &it->second : nullptr;
}

Texture* Mob_Model::get_texture(const std::string& role) const {
    const auto it = m_textures.find(role);
    return it != m_textures.end() ? it->second.get() : nullptr;
}

bool Mob_Model::load_from_file(const std::string& path) {
    return load_from_file(path, {});
}

bool Mob_Model::load_from_file(const std::string& path, const std::string& scene_name) {
    if (m_is_loaded) return false;
    cgltf_options options{};
    cgltf_data* data = nullptr;

    cgltf_result result = cgltf_parse_file(&options, path.c_str(), &data);
    if (result != cgltf_result_success) {
        LOG_ERROR("Mob_Model: cgltf_parse_file failed for " + path + " (code " + std::to_string(static_cast<int>(result)) + ")");
        return false;
    }

    const std::unique_ptr<cgltf_data, decltype(&cgltf_free)> parsed(data, cgltf_free);
    result = cgltf_load_buffers(&options, data, path.c_str());
    if (result != cgltf_result_success) {
        LOG_ERROR("Mob_Model: cgltf_load_buffers failed for " + path + " (code " + std::to_string(static_cast<int>(result)) + ")");
        return false;
    }

    if (data->meshes_count == 0) {
        LOG_ERROR("Mob_Model: no meshes in " + path);
        return false;
    }
    // Именованная сцена ограничивает меши одной фазой; для прежних моделей
    // сохраняется загрузка всех мешей из файла.
    std::vector<bool> selected_meshes(data->meshes_count, scene_name.empty());
    const cgltf_skin* selected_skin = scene_name.empty() && data->skins_count > 0 ? &data->skins[0] : nullptr;
    if (!scene_name.empty()) {
        const cgltf_scene* scene = nullptr;
        for (cgltf_size i = 0; i < data->scenes_count; ++i) {
            const auto& candidate = data->scenes[i];
            if (candidate.name && scene_name == candidate.name) {
                scene = &candidate;
                break;
            }
        }
        if (!scene) {
            LOG_ERROR("Mob_Model: scene " + scene_name + " not found in " + path);
            return false;
        }
        std::vector<const cgltf_node*> pending;
        for (cgltf_size i = 0; i < scene->nodes_count; ++i) pending.push_back(scene->nodes[i]);
        std::vector<bool> visited(data->nodes_count);
        bool saw_mesh = false;
        while (!pending.empty()) {
            const auto* node = pending.back();
            pending.pop_back();
            const auto id = static_cast<size_t>(node - data->nodes);
            if (visited[id]) continue;
            visited[id] = true;
            if (node->mesh) {
                if (saw_mesh && selected_skin != node->skin) {
                    LOG_ERROR("Mob_Model: scene " + scene_name + " mixes incompatible skins in " + path);
                    return false;
                }
                saw_mesh = true;
                selected_skin = node->skin;
                selected_meshes[static_cast<size_t>(node->mesh - data->meshes)] = true;
            }
            for (cgltf_size i = 0; i < node->children_count; ++i) pending.push_back(node->children[i]);
        }
    }

    // ---- Скелет ----
    // Индекс кости = индекс в skin.joints — это же соглашение, в котором
    // экспортированы JOINTS_0 у вершин, так что переиндексировать не нужно.
    std::unordered_map<const cgltf_node*, int> node_to_bone_index;
    if (selected_skin) {
        const cgltf_skin& skin = *selected_skin;
        m_bones.resize(skin.joints_count);

        for (cgltf_size i = 0; i < skin.joints_count; ++i) {
            node_to_bone_index[skin.joints[i]] = static_cast<int>(i);
        }

        for (cgltf_size i = 0; i < skin.joints_count; ++i) {
            const cgltf_node* node = skin.joints[i];
            Mob_Bone& bone = m_bones[i];
            bone.name = node->name ? node->name : ("bone_" + std::to_string(i));
            m_bone_name_to_index[bone.name] = static_cast<int>(i);

            const auto parent_it = node->parent ? node_to_bone_index.find(node->parent) : node_to_bone_index.end();
            bone.parent_index = (parent_it != node_to_bone_index.end()) ? parent_it->second : -1;
            if (bone.parent_index == -1) {
                // Настоящий корень этой кости в скелете, НО не обязательно
                // корень всей сцены — предки выше (Armature/масштабирующие
                // обёртки экспортёра) в skin.joints не входят, но их
                // transform всё равно нужен, см. Mob_Bone::root_parent_transform.
                bone.root_parent_transform = compute_ancestor_transform(node);
            }

            if (node->has_matrix) {
                // Редкий случай для joint'ов (обычно TRS), но на всякий случай
                // раскладываем явную матрицу на T/R/S тем же способом, что
                // и остальной код (анимации сэмплируются в T/R/S, не в матрицах).
                glm::vec3 skew; glm::vec4 perspective;
                glm::mat4 m = glm::make_mat4(node->matrix);
                glm::decompose(m, bone.bind_scale, bone.bind_rotation, bone.bind_translation, skew, perspective);
                bone.bind_rotation = glm::conjugate(bone.bind_rotation); // glm::decompose отдаёт кватернион в обратном порядке умножения
            } else {
                bone.bind_translation = node->has_translation ? glm::vec3(node->translation[0], node->translation[1], node->translation[2]) : glm::vec3(0.0f);
                bone.bind_rotation = node->has_rotation ? glm::quat(node->rotation[3], node->rotation[0], node->rotation[1], node->rotation[2]) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                bone.bind_scale = node->has_scale ? glm::vec3(node->scale[0], node->scale[1], node->scale[2]) : glm::vec3(1.0f);
            }

            if (skin.inverse_bind_matrices) {
                float m[16];
                cgltf_accessor_read_float(skin.inverse_bind_matrices, i, m, 16);
                bone.inverse_bind_matrix = glm::make_mat4(m);
            }
        }

        // BFS от всех корней (parent_index == -1) — гарантирует, что в
        // m_bone_eval_order родитель всегда встречается раньше потомка,
        // независимо от порядка skin.joints в исходном файле.
        {
            std::vector<std::vector<int>> children(m_bones.size());
            std::vector<int> roots;
            for (size_t i = 0; i < m_bones.size(); ++i) {
                if (m_bones[i].parent_index >= 0) children[m_bones[i].parent_index].push_back(static_cast<int>(i));
                else roots.push_back(static_cast<int>(i));
            }
            std::queue<int> queue;
            for (int root : roots) queue.push(root);
            while (!queue.empty()) {
                const int current = queue.front();
                queue.pop();
                m_bone_eval_order.push_back(current);
                for (int child : children[current]) queue.push(child);
            }
        }

        if (m_bones.size() > static_cast<size_t>(MAX_MOB_BONES)) {
            LOG_WARN("Mob_Model: " + path + " has " + std::to_string(m_bones.size()) +
                     " bones, more than MAX_MOB_BONES=" + std::to_string(MAX_MOB_BONES) +
                     " — extra bones will not animate correctly. Raise MAX_MOB_BONES in Mob_Model.h.");
        }

        // Sanity-check bind-позы: по определению inverseBindMatrix — это ТОЧНО
        // inverse(глобальный transform кости в bind-позе), поэтому
        // global_bind(bone) * inverse_bind_matrix(bone) обязана быть identity.
        // Если нет — TRS костей в файле не согласуется с их же
        // inverseBindMatrices (встречается у моделей из дешёвых
        // FBX→glTF конвертеров — сама модель после этого рендерится
        // перекошенной/гигантской независимо от корректности загрузчика).
        // Отдельно от MAX_MOB_BONES — это про ДАННЫЕ файла, а не про движок.
        {
            std::vector<glm::mat4> bind_global(m_bones.size(), glm::mat4(1.0f));
            for (const int bone_index : m_bone_eval_order) {
                const Mob_Bone& bone = m_bones[bone_index];
                const glm::mat4 local = glm::translate(glm::mat4(1.0f), bone.bind_translation) * glm::mat4_cast(bone.bind_rotation) * glm::scale(glm::mat4(1.0f), bone.bind_scale);
                const glm::mat4 parent = bone.parent_index >= 0 ? bind_global[bone.parent_index] : bone.root_parent_transform;
                bind_global[bone_index] = parent * local;

                const glm::mat4 residual = bind_global[bone_index] * bone.inverse_bind_matrix;
                // Диагональ НЕ годится сама по себе — у чистого поворота на
                // 90° диагональ 3x3-блока далека от (1,1,1) без всякой ошибки
                // масштаба. Инвариантная к повороту проверка — длины столбцов
                // 3x3-блока: у чистого поворота (без реального масштаба) они
                // все равны 1; отклонение — это и есть настоящий лишний масштаб.
                const float col0_len = glm::length(glm::vec3(residual[0]));
                const float col1_len = glm::length(glm::vec3(residual[1]));
                const float col2_len = glm::length(glm::vec3(residual[2]));
                const float scale_error = std::abs(col0_len - 1.0f) + std::abs(col1_len - 1.0f) + std::abs(col2_len - 1.0f);
                if (scale_error > 0.05f) {
                    LOG_WARN("Mob_Model: " + path + " — bone '" + bone.name + "' fails bind-pose sanity check "
                             "(residual scale error " + std::to_string(scale_error) + ", expected ~0). "
                             "Skinning data in this file is internally inconsistent (TRS of the joint doesn't "
                             "match its own inverseBindMatrix) — common with cheap FBX->glTF converters. "
                             "Model will likely render distorted/huge regardless of loader correctness; "
                             "re-export from Blender directly (see README convention) to fix at the source.");
                }
            }
        }
    } else if (scene_name.empty()) {
        LOG_WARN("Mob_Model: " + path + " has no skin — model will be static (no animations).");
    }

    // Именованная статическая сцена не наследует клипы из других сцен.
    const cgltf_size animation_count = scene_name.empty() || selected_skin ? data->animations_count : 0;
    for (cgltf_size a = 0; a < animation_count; ++a) {
        const cgltf_animation& src_anim = data->animations[a];
        Animation_Clip clip;
        clip.name = src_anim.name ? src_anim.name : ("Animation_" + std::to_string(a));

        for (cgltf_size c = 0; c < src_anim.channels_count; ++c) {
            const cgltf_animation_channel& src_channel = src_anim.channels[c];
            const auto bone_it = node_to_bone_index.find(src_channel.target_node);
            if (bone_it == node_to_bone_index.end()) continue; // анимируется не кость скелета — пропускаем

            const cgltf_animation_sampler* sampler = src_channel.sampler;
            const cgltf_accessor* times = sampler->input;
            const cgltf_accessor* values = sampler->output;
            const bool is_cubic = (sampler->interpolation == cgltf_interpolation_type_cubic_spline);
            // Для CUBICSPLINE на каждый ключ идёт 3 значения (in-tangent, value, out-tangent) —
            // нам нужна только середина; тангенты игнорируем и сглаживаем обычным lerp/slerp.
            const cgltf_size value_stride = is_cubic ? 3 : 1;

            // glTF хранит translation/rotation/scale одной кости отдельными каналами, а
            // Mob::compute_bone_matrices берёт для кости ПЕРВЫЙ найденный канал клипа — поэтому
            // каналы одной кости сливаем в один (раньше у кости с поворотом И смещением работал
            // только тот канал, что шёл в файле первым, а второй молча игнорировался).
            Bone_Animation_Channel channel;
            channel.bone_index = bone_it->second;
            for (auto existing = clip.channels.begin(); existing != clip.channels.end(); ++existing) {
                if (existing->bone_index == channel.bone_index) {
                    channel = std::move(*existing);
                    clip.channels.erase(existing);
                    break;
                }
            }

            for (cgltf_size k = 0; k < times->count; ++k) {
                float t = 0.0f;
                cgltf_accessor_read_float(times, k, &t, 1);
                clip.duration = std::max(clip.duration, t);

                const cgltf_size value_index = k * value_stride + (is_cubic ? 1 : 0);

                switch (src_channel.target_path) {
                    case cgltf_animation_path_type_translation:
                        channel.translation_keys.push_back({t, read_vec3(values, value_index)});
                        break;
                    case cgltf_animation_path_type_rotation:
                        channel.rotation_keys.push_back({t, read_quat(values, value_index)});
                        break;
                    case cgltf_animation_path_type_scale:
                        channel.scale_keys.push_back({t, read_vec3(values, value_index)});
                        break;
                    default:
                        break; // weights (shape keys) — не поддерживаем в этой версии
                }
            }

            if (!channel.translation_keys.empty() || !channel.rotation_keys.empty() || !channel.scale_keys.empty()) {
                clip.channels.push_back(std::move(channel));
            }
        }

        m_animations.emplace(clip.name, std::move(clip));
    }

    // ---- Меш ----
    // Модели, скачанные готовыми (Sketchfab и т.п.), почти всегда приходят НЕ одним
    // Join'нутым объектом, а отдельным mesh на каждую часть тела (тело/ноги/голова —
    // как раз случай minecraft_pig.glb: 7 мешей на один скелет). Поэтому здесь
    // собираем ВСЕ триангулированные примитивы всех мешей в один общий буфер:
    // раз они скиннятся на один и тот же skin, JOINTS_0 у них уже в одной системе
    // индексов кости, склейка — это просто конкатенация с сдвигом индексов.
    std::vector<Mob_Vertex> vertices;
    std::vector<uint32_t> indices;
    const cgltf_material* first_material = nullptr;
    m_primitive_ranges.clear();
    std::vector<bool> used_materials(data->materials_count, scene_name.empty());

    for (cgltf_size mesh_i = 0; mesh_i < data->meshes_count; ++mesh_i) {
        if (!selected_meshes[mesh_i]) continue;
        const cgltf_mesh& mesh = data->meshes[mesh_i];
        for (cgltf_size prim_i = 0; prim_i < mesh.primitives_count; ++prim_i) {
            const cgltf_primitive& primitive = mesh.primitives[prim_i];
            if (primitive.type != cgltf_primitive_type_triangles) {
                LOG_WARN("Mob_Model: " + path + " — skipping non-triangle primitive in mesh " + std::to_string(mesh_i));
                continue;
            }

            const cgltf_accessor* position_accessor = nullptr;
            const cgltf_accessor* normal_accessor = nullptr;
            const cgltf_accessor* uv_accessor = nullptr;
            const cgltf_accessor* joints_accessor = nullptr;
            const cgltf_accessor* weights_accessor = nullptr;

            for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
                const cgltf_attribute& attr = primitive.attributes[i];
                switch (attr.type) {
                    case cgltf_attribute_type_position: position_accessor = attr.data; break;
                    case cgltf_attribute_type_normal:   normal_accessor = attr.data; break;
                    case cgltf_attribute_type_texcoord: if (!uv_accessor) uv_accessor = attr.data; break;
                    case cgltf_attribute_type_joints:   if (!joints_accessor) joints_accessor = attr.data; break;
                    case cgltf_attribute_type_weights:  if (!weights_accessor) weights_accessor = attr.data; break;
                    default: break;
                }
            }

            if (!position_accessor) {
                LOG_WARN("Mob_Model: " + path + " — mesh " + std::to_string(mesh_i) + " has no POSITION, skipped");
                continue;
            }

            const size_t first_index = indices.size();
            const uint32_t base_vertex = static_cast<uint32_t>(vertices.size());
            const cgltf_size vertex_count = position_accessor->count;
            vertices.resize(vertices.size() + vertex_count);

            for (cgltf_size i = 0; i < vertex_count; ++i) {
                Mob_Vertex& v = vertices[base_vertex + i];
                v.position = read_vec3(position_accessor, i);
                if (normal_accessor) v.normal = read_vec3(normal_accessor, i);
                if (uv_accessor) {
                    float uv[2] = {0.0f, 0.0f};
                    cgltf_accessor_read_float(uv_accessor, i, uv, 2);
                    v.uv = {uv[0], uv[1]};
                }
                if (joints_accessor && weights_accessor) {
                    unsigned int j[4] = {0, 0, 0, 0};
                    float w[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                    cgltf_accessor_read_uint(joints_accessor, i, j, 4);
                    cgltf_accessor_read_float(weights_accessor, i, w, 4);
                    v.joint_indices = {static_cast<int>(j[0]), static_cast<int>(j[1]), static_cast<int>(j[2]), static_cast<int>(j[3])};
                    v.joint_weights = {w[0], w[1], w[2], w[3]};
                }
            }

            if (primitive.indices) {
                const cgltf_size index_count = primitive.indices->count;
                indices.reserve(indices.size() + index_count);
                for (cgltf_size i = 0; i < index_count; ++i) {
                    unsigned int idx = 0;
                    cgltf_accessor_read_uint(primitive.indices, i, &idx, 1);
                    indices.push_back(base_vertex + idx);
                }
            } else {
                // Без индексного буфера — считаем вершины идущими тройками треугольников.
                indices.reserve(indices.size() + vertex_count);
                for (cgltf_size i = 0; i < vertex_count; ++i) indices.push_back(base_vertex + static_cast<uint32_t>(i));
            }

            if (!first_material && primitive.material) first_material = primitive.material;
            Mob_Model::Primitive_Range range;
            range.first_index = first_index;
            range.index_count = indices.size() - first_index;
            if (primitive.material) {
                const size_t material_index = static_cast<size_t>(primitive.material - data->materials);
                range.material_name = primitive.material->name ? primitive.material->name : "";
                used_materials[material_index] = true;
                range.texture_role = "material_" + std::to_string(material_index);
            }
            if (range.index_count) m_primitive_ranges.push_back(std::move(range));
        }
    }

    if (vertices.empty()) {
        LOG_ERROR("Mob_Model: no usable geometry found in " + path);
        return false;
    }

    m_index_count = indices.size();
    m_cpu_vertices = vertices;
    m_cpu_indices = indices;
    m_vulkan_asset.reset();
    m_visual_rig.reset();

    // ---- Текстуры ----
    // Per-material textures: the sheep body and fleece use distinct PNGs in its GLB.
    // The previous single-texture renderer painted both with the first material.
    const std::string base_dir = parent_directory(path);
    for (cgltf_size material_i = 0; material_i < data->materials_count; ++material_i) {
        if (!used_materials[material_i]) continue;
        const cgltf_material& mat = data->materials[material_i];
        if (mat.has_pbr_metallic_roughness && mat.pbr_metallic_roughness.base_color_texture.texture) {
            if (auto tex = load_texture_from_gltf_image(mat.pbr_metallic_roughness.base_color_texture.texture, base_dir)) {
                m_textures["material_" + std::to_string(material_i)] = std::move(tex);
            }
        }
    }
    if (first_material) {
        const std::string base_dir = parent_directory(path);

        if (first_material->has_pbr_metallic_roughness && first_material->pbr_metallic_roughness.base_color_texture.texture) {
            // Keep legacy fallback alive for models without per-primitive materials.
            if (auto tex = load_texture_from_gltf_image(first_material->pbr_metallic_roughness.base_color_texture.texture, base_dir)) {
                m_textures["albedo"] = std::move(tex);
            }
        }
        if (first_material->normal_texture.texture) {
            if (auto tex = load_texture_from_gltf_image(first_material->normal_texture.texture, base_dir)) {
                m_textures["normal"] = std::move(tex);
            }
        }
    }
    if (!get_texture("albedo")) {
        LOG_WARN("Mob_Model: " + path + " has no base color texture — mob will render untextured (magenta fallback recommended in shader).");
    }

    m_is_loaded = true;
    LOG_INFO("Mob_Model loaded: " + path + (scene_name.empty() ? "" : " #" + scene_name) + " (" + std::to_string(vertices.size()) + " verts, " +
             std::to_string(m_bones.size()) + " bones, " + std::to_string(m_animations.size()) + " animations)");
    return true;
}

void Mob_Model::upload_mesh(const std::vector<Mob_Vertex>& vertices, const std::vector<uint32_t>& indices) const {

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glGenBuffers(1, &m_ebo);

    if (!m_vao || !m_vbo || !m_ebo) return;
    glBindVertexArray(m_vao);

    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Mob_Vertex)), vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)), indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0); // position
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Mob_Vertex), reinterpret_cast<void*>(offsetof(Mob_Vertex, position)));

    glEnableVertexAttribArray(1); // normal
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Mob_Vertex), reinterpret_cast<void*>(offsetof(Mob_Vertex, normal)));

    glEnableVertexAttribArray(2); // uv
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Mob_Vertex), reinterpret_cast<void*>(offsetof(Mob_Vertex, uv)));

    glEnableVertexAttribArray(3); // joint indices (целые!)
    glVertexAttribIPointer(3, 4, GL_INT, sizeof(Mob_Vertex), reinterpret_cast<void*>(offsetof(Mob_Vertex, joint_indices)));

    glEnableVertexAttribArray(4); // joint weights
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Mob_Vertex), reinterpret_cast<void*>(offsetof(Mob_Vertex, joint_weights)));

    glBindVertexArray(0);
}

// Per-bone local hit volumes: authored from the same skinned vertices that the GPU renders.
// Cached once per model; per-instance raycasts transform just 8 corners per volume.
const std::vector<Mob_Model::Hit_Region>& Mob_Model::get_hit_regions() const {
    if (m_hit_regions_ready) return m_hit_regions;
    m_hit_regions_ready = true;
    if (m_bones.empty() || m_cpu_vertices.empty()) return m_hit_regions;
    std::vector<glm::vec3> lows(m_bones.size(), glm::vec3(1e30f));
    std::vector<glm::vec3> highs(m_bones.size(), glm::vec3(-1e30f));
    std::vector<int> counts(m_bones.size(), 0);
    for (const Mob_Vertex& v : m_cpu_vertices) {
        int dominant = -1;
        float best_weight = 0.0f;
        for (int j = 0; j < 4; ++j) {
            if (v.joint_weights[j] > best_weight && v.joint_indices[j] >= 0 &&
                v.joint_indices[j] < static_cast<int>(m_bones.size())) {
                dominant = v.joint_indices[j];
                best_weight = v.joint_weights[j];
            }
        }
        if (dominant < 0) continue;
        const glm::vec3 local = glm::vec3(m_bones[dominant].inverse_bind_matrix * glm::vec4(v.position, 1.0f));
        if (glm::any(glm::isnan(local)) || glm::any(glm::isinf(local)) ||
            glm::any(glm::greaterThan(glm::abs(local), glm::vec3(8.0f)))) continue;
        lows[dominant] = glm::min(lows[dominant], local);
        highs[dominant] = glm::max(highs[dominant], local);
        ++counts[dominant];
    }
    for (size_t i = 0; i < m_bones.size(); ++i) {
        if (counts[i] < 3) continue;
        std::string name = m_bones[i].name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if(name.starts_with("cloth_") || name.starts_with("prop_"))continue;
        Mob_Hit_Zone zone = Mob_Hit_Zone::Torso;
        if (name.find("head") != std::string::npos || name.find("neck") != std::string::npos) zone = Mob_Hit_Zone::Head;
        else if (name.find("leg") != std::string::npos || name.find("foot") != std::string::npos) zone = Mob_Hit_Zone::Leg;
        else if (name.find("arm") != std::string::npos || name.find("hand") != std::string::npos) zone = Mob_Hit_Zone::Arm;
        // 'Root' vertices are retained as torso: no missing mesh pieces between joints.
        m_hit_regions.push_back(Hit_Region{static_cast<int>(i), zone, lows[i], highs[i],
                                           glm::inverse(m_bones[i].inverse_bind_matrix)});
    }
    return m_hit_regions;
}

std::shared_ptr<const OptiCraft::Vulkan::EntityAsset> Mob_Model::vulkan_asset() const {
    using namespace OptiCraft::Vulkan;
    if(m_vulkan_asset)return m_vulkan_asset;
    auto asset=std::make_shared<EntityAsset>();
    asset->vertices.reserve(m_cpu_vertices.size());
    for(const auto& v:m_cpu_vertices){
        EntityVertex x{};
        for(int i=0;i<3;++i){x.position[i]=v.position[i];x.normal[i]=v.normal[i];}
        for(int i=0;i<2;++i)x.uv[i]=v.uv[i];
        for(int i=0;i<4;++i){x.joints[i]=v.joint_indices[i];x.weights[i]=v.joint_weights[i];}
        asset->vertices.push_back(x);
    }
    asset->indices=m_cpu_indices;
    asset->textures.emplace_back(); // white fallback
    std::unordered_map<const Texture*,uint32_t> textures;
    auto textureIndex=[&](const std::string& role){
        const Texture* tex=get_texture(role);if(!tex)tex=get_texture("albedo");
        if(!tex || tex->model_rgba().empty())return 0u;
        if(auto it=textures.find(tex);it!=textures.end())return it->second;
        uint32_t id=uint32_t(asset->textures.size());
        asset->textures.push_back({uint32_t(tex->get_width()),uint32_t(tex->get_height()),tex->model_rgba()});
        textures.emplace(tex,id);return id;
    };
    for(const auto& range:m_primitive_ranges)
        asset->primitives.push_back({uint32_t(range.first_index),uint32_t(range.index_count),textureIndex(range.texture_role),range.material_name});
    if(asset->primitives.empty())asset->primitives.push_back({0,uint32_t(asset->indices.size()),textureIndex("albedo"),{}});
    m_vulkan_asset=asset;return asset;
}

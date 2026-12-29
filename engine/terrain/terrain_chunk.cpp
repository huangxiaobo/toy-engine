#include <glad/gl.h>
#include "terrain_chunk.h"
#include "noise.h"
#include "../mesh/mesh.h"
#include "../technique/technique_light.h"
#include "../technique/technique_terrain.h"
#include "../material/material.h"
#include "../light/light.h"
#include "../render_context.h"
#include "../utils/gl_state_guard.h"
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>

/*
 * 构造函数
 *
 * 记录平面参数与噪声生成器，网格在 GenerateMesh() 中一次性生成。
 * 注意：噪声指针由 TerrainManager 持有（不拥有），生命周期由管理器保证。
 */
TerrainChunk::TerrainChunk(float planeSize, int resolution,
                           const Noise* noise, float heightScale)
    : m_plane_size(planeSize)
    , m_resolution(resolution)
    , m_noise(noise)
    , m_height_scale(heightScale)
    , m_technique(nullptr)
    , m_texture_id(0) {
}

TerrainChunk::~TerrainChunk() {
    // m_mesh 为 unique_ptr，自动释放
}

/*
 * 设置技术（着色器+材质）
 *
 * 同步更新已生成的网格；若网格尚未生成，
 * 生成时将在 GenerateMesh() 中自动应用已绑定的技术。
 * 关键：此 setter 必须在 Init() 中于 GenerateMesh() 之前调用，
 * 以确保技术在 mesh 创建时即已就绪。若逆序，请确保 afterward
 * 调用 GenerateMesh() 以重新应用技术。
 */
void TerrainChunk::SetTechnique(Technique* tech) {
    m_technique = tech;
    // 缓存技术类型，避免每帧在 Draw() 中进行 dynamic_cast
    if (m_technique) {
        m_cached_tech_type = m_technique->GetType();
    } else {
        m_cached_tech_type = TechniqueTypeBase;
    }
    if (m_mesh) {
        m_mesh->SetEffect(tech);
    }
}

/*
 * 设置地形纹理
 *
 * 同步更新已生成的网格；若网格尚未生成，
 * 生成时将在 GenerateMesh() 中自动应用已绑定的纹理。
 * 关键：此 setter 必须在 Init() 中于 GenerateMesh() 之前调用，
 * 以确保纹理在 mesh 创建时即已就绪。若逆序，请确保 afterward
 * 调用 GenerateMesh() 以重新应用纹理。
 */
void TerrainChunk::SetTexture(unsigned int textureID) {
    m_texture_id = textureID;
    if (m_mesh) {
        m_mesh->SetTexture(textureID);
    }
}

/*
 * 生成网格（幂等：只生成一次）
 *
 * 流程：
 *   1. 生成平面顶点和索引（无高度）
 *   2. 应用噪声高度
 *   3. 计算法线
 *   4. 创建OpenGL网格对象
 *
 * 无 LOD：整个地形只有一个固定分辨率的网格，不存在多级细节切换。
 */
void TerrainChunk::GenerateMesh() {
    // 已生成则跳过
    if (m_mesh) {
        return;
    }

    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;

    // 1. 生成平面顶点和索引
    GeneratePlaneVertices(vertices, indices);

    // 2. 应用噪声高度
    ApplyHeightToVertices(vertices);

    // 3. 计算法线
    CalculateNormals(vertices, indices);

    // 4. 创建Mesh对象
    Mesh* mesh = new Mesh(vertices, indices);
    mesh->SetDrawMode(GL_TRIANGLES);

    // 设置mesh的着色器效果（若已绑定）
    if (m_technique) {
        mesh->SetEffect(m_technique);
    }

    if (m_texture_id != 0) {
        mesh->SetTexture(m_texture_id);
    }

    m_mesh.reset(mesh);
}

/*
 * 生成平面网格顶点和索引
 *
 * 顶点布局：
 *   (resolution+1) × (resolution+1) 个顶点
 *   形成 resolution × resolution 个四边形（每个四边形2个三角形）
 *
 * 坐标系：
 *   X轴：水平向右
 *   Z轴：水平向前
 *   Y轴：垂直向上（高度由噪声决定）
 *
 * 平面以世界原点为中心，覆盖 [-planeSize/2, +planeSize/2].
 */
void TerrainChunk::GeneratePlaneVertices(std::vector<Vertex>& vertices,
                                         std::vector<unsigned int>& indices) const {
    vertices.clear();
    indices.clear();

    int resolution = m_resolution;
    float halfSize = m_plane_size * 0.5f;
    float cellSize = m_plane_size / resolution;

    // 纹理重复次数：每 20 世界单位平铺一次纹理
    // （与原 chunkSize=100、每 chunk 平铺 5 次 的纹理密度保持一致）
    float textureRepeat = m_plane_size / 20.0f;

    // 生成顶点
    for (int z = 0; z <= resolution; z++) {
        for (int x = 0; x <= resolution; x++) {
            // 世界坐标（以原点为中心）
            float worldX = -halfSize + x * cellSize;
            float worldZ = -halfSize + z * cellSize;

            // 纹理坐标（平铺）
            float texX = static_cast<float>(x) / resolution * textureRepeat;
            float texZ = static_cast<float>(z) / resolution * textureRepeat;

            Vertex vertex;
            vertex.m_position = glm::vec3(worldX, 0.0f, worldZ);
            vertex.m_color = glm::vec3(1.0f, 1.0f, 1.0f);
            vertex.m_normal = glm::vec3(0.0f, 1.0f, 0.0f);
            vertex.m_tex_coords = glm::vec2(texX, texZ);
            vertex.m_tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            vertex.m_bitangent = glm::vec3(0.0f, 0.0f, 1.0f);

            vertices.push_back(vertex);
        }
    }

    // 生成三角形索引
    for (int z = 0; z < resolution; z++) {
        for (int x = 0; x < resolution; x++) {
            unsigned int topLeft = z * (resolution + 1) + x;
            unsigned int topRight = topLeft + 1;
            unsigned int bottomLeft = (z + 1) * (resolution + 1) + x;
            unsigned int bottomRight = bottomLeft + 1;

            // 第一个三角形（逆时针）
            indices.push_back(topLeft);
            indices.push_back(bottomLeft);
            indices.push_back(topRight);

            // 第二个三角形（逆时针）
            indices.push_back(topRight);
            indices.push_back(bottomLeft);
            indices.push_back(bottomRight);
        }
    }
}

/*
 * 应用噪声高度到顶点
 *
 * 使用FBM（分形布朗运动）生成自然地形
 * 多层噪声叠加产生从大山脉到小岩石的细节层次
 */
void TerrainChunk::ApplyHeightToVertices(std::vector<Vertex>& vertices) const {
    if (!m_noise) return;

    for (auto& vertex : vertices) {
        // 使用世界坐标采样噪声
        float height = m_noise->FBM(
            vertex.m_position.x * 0.01f,  // 缩放因子控制地形"密度"
            vertex.m_position.z * 0.01f,
            6,      // 6层噪声
            2.0f,   // 频率倍增
            0.5f    // 振幅衰减
        );

        // 映射到 [0, heightScale] 范围（heightScale=0 时地形保持平坦）
        vertex.m_position.y = (height * 0.5f + 0.5f) * m_height_scale;
    }
}

/*
 * 计算顶点法线
 *
 * 使用面积加权法：对于每个三角形，计算其面法线
 * 然后将面法线累加到三角形的三个顶点
 * 最后归一化顶点法线
 */
void TerrainChunk::CalculateNormals(std::vector<Vertex>& vertices,
                                    const std::vector<unsigned int>& indices) const {
    // 重置所有法线
    for (auto& v : vertices) {
        v.m_normal = glm::vec3(0.0f);
    }

    // 遍历所有三角形
    for (size_t i = 0; i < indices.size(); i += 3) {
        unsigned int i0 = indices[i];
        unsigned int i1 = indices[i + 1];
        unsigned int i2 = indices[i + 2];

        glm::vec3& v0 = vertices[i0].m_position;
        glm::vec3& v1 = vertices[i1].m_position;
        glm::vec3& v2 = vertices[i2].m_position;

        // 计算两条边
        glm::vec3 edge1 = v1 - v0;
        glm::vec3 edge2 = v2 - v0;

        // 面法线（叉积）
        glm::vec3 faceNormal = glm::cross(edge1, edge2);

        // 累加到顶点法线
        vertices[i0].m_normal += faceNormal;
        vertices[i1].m_normal += faceNormal;
        vertices[i2].m_normal += faceNormal;
    }

    // 归一化
    for (auto& v : vertices) {
        v.m_normal = glm::normalize(v.m_normal);
    }
}

/*
 * 绘制地形网格
 *
 * 流程：
 *   1. 设置着色器和材质
 *   2. 绘制网格
 *
 * 无 LOD：直接绘制唯一的固定分辨率网格，无需按距离切换细节等级。
 */
void TerrainChunk::Draw(const RenderContext &ctx) {
    // 检查网格是否已生成
    if (!m_mesh) {
        return;
    }

    // 设置着色器
    if (m_technique && m_cached_tech_type == TechniqueTypeLight) {
        auto tech = m_technique;
        tech->Enable();
        tech->SetLights(ctx.m_lights);
        tech->SetUniform("gViewPos", ctx.m_camera);

        // 设置投影和视图矩阵
        tech->SetProjectionMatrix(ctx.m_projection);
        tech->SetViewMatrix(ctx.m_view);

        // 模型矩阵（单位矩阵，因为顶点已在世界坐标）
        constexpr auto modelMatrix = glm::mat4(1.0f);
        tech->SetModelMatrix(modelMatrix);

        // 若使用地形专用技术 TechniqueTerrain，额外：
        //   1. 把地面漫反射纹理显式绑定到纹理单元0
        //   2. 应用阴影状态（绑定单元2 深度贴图 + 上传 shadowMap/lightSpace/gUseShadow）
        // 阴影状态直接取自 RenderContext.shadow，与模型共用同一条状态通道
        if (m_cached_tech_type == TechniqueTypeLight && m_technique) {
            // TechniqueLight 始终有地形专用的转换机会
            // 我们需要检查它是否真正是 TechniqueTerrain，因为在不知道具体类型的情况下无法 static_cast
            if (auto terrainTech = dynamic_cast<TechniqueTerrain*>(m_technique)) {
                if (m_texture_id != 0) {
                    GLActiveTextureGuard activeTexture;
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, m_texture_id);
                    terrainTech->SetGroundTexture(0);
                }
                terrainTech->ApplyShadowState(ctx.m_shadow);
            }
        }
    }

    // 绘制网格。传 nullptr：地形材质由 init 一次性上传到地形专属技术，该技术不跨模型共享
    m_mesh->Draw(ctx, glm::mat4(1.0f), nullptr);
}
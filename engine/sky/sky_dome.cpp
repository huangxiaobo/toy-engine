#include <glad/gl.h>

#include "sky_dome.h"
#include "../technique/technique.h"
#include "../render_context.h"
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <cmath>
#include <iostream>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

SkyDome::SkyDome() {
}

SkyDome::~SkyDome() {
    if (m_effect) {
        delete m_effect;
        m_effect = nullptr;
    }
    if (m_vao) {
        glDeleteVertexArrays(1, &m_vao);
    }
    if (m_vbo) {
        glDeleteBuffers(1, &m_vbo);
    }
    if (m_ebo) {
        glDeleteBuffers(1, &m_ebo);
    }
}

void SkyDome::Init(float radius, int sectors, int stacks) {
    m_radius = radius;
    m_sectors = sectors;
    m_stacks = stacks;

    m_effect = new Technique(
        "sky",
        "./resource/shader/sky.vert",
        "./resource/shader/sky.frag"
    );

    GenerateSphere(radius, sectors, stacks);
}

/*
 * 生成全球体网格
 *
 * 使用经纬度参数化生成完整球体（从南极到北极）。
 * 顶点格式：position (vec3) + normal (vec3)
 * 法线方向与位置相同（归一化后即为方向向量），用于计算渐变。
 *
 * 球面参数方程：
 *   x = r * cos(latitude) * cos(longitude)
 *   y = r * sin(latitude)                    // 纬度从 -PI/2（南极）到 PI/2（北极）
 *   z = r * cos(latitude) * sin(longitude)
 *
 * 为何用全球而非半球：天空穹只画 y>0 时，低头/俯视/正侧视图里
 * 地平线以下没有几何覆盖，会露出视口底色。全球体配合片元着色器的
 * 下半球地面雾色过渡，任何视角都不会漏底色。
 */
void SkyDome::GenerateSphere(float radius, int sectors, int stacks) {
    std::vector<float> vertices;
    std::vector<unsigned int> indices;

    // 生成顶点
    // 纬度从 -PI/2（南极）到 PI/2（北极），共 stacks+1 行
    for (int stack = 0; stack <= stacks; ++stack) {
        // 纬度角：-PI/2 = 南极，0 = 赤道，PI/2 = 北极
        float latitude = (static_cast<float>(stack) / stacks - 0.5f) * static_cast<float>(M_PI);

        // 经度从 0 到 2*PI，共 sectors+1 列（首尾相连）
        for (int sector = 0; sector <= sectors; ++sector) {
            // 经度角：0 到 2*PI
            float longitude = (static_cast<float>(sector) / sectors) * 2.0f * static_cast<float>(M_PI);

            // 球面坐标转笛卡尔坐标
            float x = radius * cosf(latitude) * cosf(longitude);
            float y = radius * sinf(latitude);
            float z = radius * cosf(latitude) * sinf(longitude);

            // 位置
            vertices.push_back(x);
            vertices.push_back(y);
            vertices.push_back(z);

            // 法线（归一化后即为方向向量，用于渐变计算）
            float nx = cosf(latitude) * cosf(longitude);
            float ny = sinf(latitude);
            float nz = cosf(latitude) * sinf(longitude);
            vertices.push_back(nx);
            vertices.push_back(ny);
            vertices.push_back(nz);
        }
    }

    // 生成三角形索引
    // 每个网格单元由两个三角形组成
    for (int stack = 0; stack < stacks; ++stack) {
        for (int sector = 0; sector < sectors; ++sector) {
            // 当前行和下一行的顶点索引
            int current = stack * (sectors + 1) + sector;
            int next = current + sectors + 1;

            // 第一个三角形
            indices.push_back(current);
            indices.push_back(next);
            indices.push_back(current + 1);

            // 第二个三角形
            indices.push_back(current + 1);
            indices.push_back(next);
            indices.push_back(next + 1);
        }
    }

    m_index_count = static_cast<unsigned int>(indices.size());

    // 创建 OpenGL 缓冲区对象
    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glGenBuffers(1, &m_ebo);

    glBindVertexArray(m_vao);

    // 上传顶点数据
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 vertices.size() * sizeof(float),
                 vertices.data(),
                 GL_STATIC_DRAW);

    // 上传索引数据
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 indices.size() * sizeof(unsigned int),
                 indices.data(),
                 GL_STATIC_DRAW);

    // 顶点属性 0：位置 (vec3)
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          6 * sizeof(float), (void *) 0);

    // 顶点属性 1：法线 (vec3)
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE,
                          6 * sizeof(float), (void *) (3 * sizeof(float)));

    glBindVertexArray(0);
}

void SkyDome::Draw(const RenderContext &ctx) {
    if (!m_effect || m_index_count == 0) return;

    // 激活着色器
    m_effect->Enable();

    // 设置变换矩阵
    m_effect->SetProjectionMatrix(ctx.m_projection);
    m_effect->SetViewMatrix(ctx.m_view);

    // 模型矩阵：仅平移到摄像机位置（天空穹始终以摄像机为中心）
    glm::mat4 model = glm::mat4(1.0f);
    model = glm::translate(model, ctx.m_camera);
    m_effect->SetModelMatrix(model);

    // 设置渐变颜色
    m_effect->SetUniform("horizonColor", m_horizon_color);
    m_effect->SetUniform("zenithColor", m_zenith_color);
    m_effect->SetUniform("groundColor", m_ground_color);

    // 临时切换深度函数为 GL_LEQUAL，允许天空穹在远裁剪面（depth=1.0）通过深度测试
    glDepthFunc(GL_LEQUAL);

    // 绘制全球体
    glBindVertexArray(m_vao);
    glDrawElements(GL_TRIANGLES, m_index_count, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    // 恢复默认深度函数
    glDepthFunc(GL_LESS);
}

void SkyDome::SetHorizonColor(const glm::vec3 &color) {
    m_horizon_color = color;
}

void SkyDome::SetZenithColor(const glm::vec3 &color) {
    m_zenith_color = color;
}

void SkyDome::SetGroundColor(const glm::vec3 &color) {
    m_ground_color = color;
}

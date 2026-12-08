#pragma once

#include <memory>

class Technique;
#include <glad/gl.h> // 必须在所有库的顶部

// 全屏三角形 VAO 与后处理参数；场景颜色纹理由调用方每帧传入
class PostProcessPass {
public:
    PostProcessPass();
    ~PostProcessPass();

    // 初始化：创建全屏四边形 VAO 和调色板纹理
    void Init();

    // ---- 独立可控的后处理参数 ----

    // 吨映射开关：开启时应用 ACES + gamma tone mapping，关闭时全屏直通
    void SetToneMappingEnabled(bool enabled);
    bool IsToneMappingEnabled() const;

    // 曝光系数（>1 提亮 / <1 压暗），ACES 映射前乘入 HDR 线性值，运行时可调
    void SetExposure(float exposure);
    float GetExposure() const;

    // 饱和度（>1 彩色 / <1 灰暗），在 tonemap+gamma 后调整，默认 1.0 不调整，运行时可调
    void SetSaturation(float sat);
    float GetSaturation() const;

    // 对比度（>1 增强 / <1 软化），在 tonemap+gamma 后调整，默认 1.0 不调整，运行时可调
    void SetContrast(float contrast);
    float GetContrast() const;

    // 后处理是否完全启用（tone mapping + color grading 合在一起的开关）
    void SetPostProcessingEnabled(bool enabled);
    bool IsPostProcessingEnabled() const;

    // 完整渲染：采样 HDR 场景纹理，可选 tone mapping + color grading，输出到默认缓冲
    void Render(unsigned int scene_color_texture);

private:
    std::unique_ptr<Technique> m_post_tech;
    // Core Profile 未绑定 VAO 时绘制会报错，而全屏三角形坐标由 gl_VertexID 生成，
    // 故需一个空 VAO 占位
    unsigned int m_post_vao = 0;

    // 独立参数控制
    bool m_tone_mapping_enabled = true;
    float m_exposure = 1.0f;
    float m_saturation = 1.0f;
    float m_contrast = 1.0f;

    // 合开关：若关闭，直通输出不做任何后处理
    bool m_post_processing_enabled = true;
};

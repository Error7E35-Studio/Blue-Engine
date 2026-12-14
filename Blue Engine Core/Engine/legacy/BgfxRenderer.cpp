// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define _CRT_SECURE_NO_WARNINGS
#include "BgfxRenderer.h"

#include <bgfx/bgfx.h>
#include <bgfx/platform.h>
#include <windows.h>
#include <stdio.h>
#include <cstdio>

/*
// ===== 顶点结构 =====
struct PosColorVertex
{
    float x, y, z;
    uint32_t abgr;
};

// ===== layout =====
static bgfx::VertexLayout layout;

// ===== 数据 =====
static PosColorVertex vertices[] =
{
    {  0.0f,  0.5f, 0.0f, 0xff0000ff },
    { -0.5f, -0.5f, 0.0f, 0xff00ff00 },
    {  0.5f, -0.5f, 0.0f, 0xffff0000 },
};

// ===== 句柄 =====
static bgfx::VertexBufferHandle vbh;
static bgfx::ProgramHandle program;

// ===== shader加载 =====
bgfx::ShaderHandle loadShader(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f)
    {
        MessageBoxA(NULL, path, "Shader not found", MB_OK);
        return BGFX_INVALID_HANDLE;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    const bgfx::Memory* mem = bgfx::alloc(size);
    fread(mem->data, 1, size, f);
    fclose(f);

    return bgfx::createShader(mem);
}

// ===== Init =====
void BgfxRenderer::Init(void* window, uint32_t width, uint32_t height)
{
    bgfx::Init init;
    init.type = bgfx::RendererType::Count;
    init.platformData.nwh = window;
    init.resolution.width = width;
    init.resolution.height = height;
    init.resolution.reset = BGFX_RESET_VSYNC;

    if (!bgfx::init(init))
    {
        MessageBoxA(NULL, "bgfx init failed!", "Error", MB_OK);
        return;
    }

    // ===== layout =====
    layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    // ===== 顶点缓冲 =====
    vbh = bgfx::createVertexBuffer(
        bgfx::makeRef(vertices, sizeof(vertices)),
        layout
    );

    // ===== shader =====
    bgfx::ShaderHandle vs = loadShader("shader/vs_cubes.bin");
    bgfx::ShaderHandle fs = loadShader("shader/fs_cubes.bin");

    program = bgfx::createProgram(vs, fs, true);

    // ===== 视图 =====
    bgfx::setViewClear(0,
        BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
        0x303030ff);

    bgfx::setViewRect(0, 0, 0, width, height);
}

// ===== 每帧 =====
void BgfxRenderer::SetCameraMatrices(const float* view, const float* proj)
{
    bgfx::setViewTransform(0, view, proj);
}

void BgfxRenderer::BeginFrame()
{
    bgfx::touch(0);

    float mtx[16] =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    bgfx::setTransform(mtx);

    bgfx::setVertexBuffer(0, vbh);


    bgfx::setState(
        BGFX_STATE_WRITE_RGB |
        BGFX_STATE_WRITE_A |
        BGFX_STATE_WRITE_Z |
        BGFX_STATE_DEPTH_TEST_LESS
    );

    bgfx::submit(0, program);
}

void BgfxRenderer::EndFrame()
{
    bgfx::frame();
}

// ===== 关闭 =====
void BgfxRenderer::Shutdown()
{
    bgfx::shutdown();
}*/
// BgfxRenderer.cpp





// ===== 顶点结构 =====
struct PosColorVertex
{
    float x;
    float y;
    float z;
    uint32_t abgr;
};

// ===== 数据：先画三角形，不用 index buffer =====
static PosColorVertex vertices[] =
{
    {  0.0f,  0.5f, 0.0f, 0xff0000ff }, // 红
    { -0.5f, -0.5f, 0.0f, 0xff00ff00 }, // 绿
    {  0.5f, -0.5f, 0.0f, 0xffff0000 }, // 蓝
};

// ===== shader加载 =====
static bgfx::ShaderHandle loadShader(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f)
    {
        MessageBoxA(NULL, path, "Shader not found", MB_OK);
        return BGFX_INVALID_HANDLE;
    }

    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0)
    {
        fclose(f);
        MessageBoxA(NULL, path, "Shader file is empty", MB_OK);
        return BGFX_INVALID_HANDLE;
    }

    const bgfx::Memory* mem = bgfx::alloc(static_cast<uint32_t>(size));
    fread(mem->data, 1, static_cast<size_t>(size), f);
    fclose(f);

    return bgfx::createShader(mem);
}

// ===== Init =====
void BgfxRenderer::Init(void* window, uint32_t width, uint32_t height)
{
    m_width = width;
    m_height = height;

    bgfx::Init init;
    init.type = bgfx::RendererType::Count;
    init.platformData.nwh = window;
    init.resolution.width = width;
    init.resolution.height = height;
    init.resolution.reset = BGFX_RESET_VSYNC;

    if (!bgfx::init(init))
    {
        MessageBoxA(NULL, "bgfx init failed!", "Error", MB_OK);
        return;
    }

    // ===== layout =====
    m_layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    // ===== 顶点缓冲 =====
    m_vbh = bgfx::createVertexBuffer(
        bgfx::makeRef(vertices, sizeof(vertices)),
        m_layout
    );

    if (!bgfx::isValid(m_vbh))
    {
        MessageBoxA(NULL, "createVertexBuffer failed", "bgfx error", MB_OK);
        return;
    }

    // ===== shader =====
    bgfx::ShaderHandle vs = loadShader("shader/vs_cubes.bin");
    bgfx::ShaderHandle fs = loadShader("shader/fs_cubes.bin");

    if (!bgfx::isValid(vs))
    {
        MessageBoxA(NULL, "vs_cubes.bin invalid", "Shader Error", MB_OK);
        return;
    }

    if (!bgfx::isValid(fs))
    {
        MessageBoxA(NULL, "fs_cubes.bin invalid", "Shader Error", MB_OK);
        return;
    }

    m_program = bgfx::createProgram(vs, fs, true);

    if (!bgfx::isValid(m_program))
    {
        MessageBoxA(NULL, "createProgram failed", "Shader Error", MB_OK);
        return;
    }

    // ===== 视图 =====
    bgfx::setViewClear(
        0,
        BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
        0x303030ff,
        1.0f,
        0
    );

    bgfx::setViewRect(0, 0, 0, width, height);
}

// ===== 每帧 =====
void BgfxRenderer::SetCameraMatrices(const float* view, const float* proj)
{
    bgfx::setViewTransform(0, view, proj);
}

void BgfxRenderer::BeginFrame()
{
    bgfx::touch(0);

    if (!bgfx::isValid(m_vbh) || !bgfx::isValid(m_program))
        return;

    float mtx[16] =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };

    bgfx::setTransform(mtx);
    bgfx::setVertexBuffer(0, m_vbh);

    // 先不写 Z，也不做深度测试，排除深度问题
    bgfx::setState(
        BGFX_STATE_WRITE_RGB |
        BGFX_STATE_WRITE_A
    );

    bgfx::submit(0, m_program);
}

void BgfxRenderer::EndFrame()
{
    bgfx::frame();
}

// ===== 关闭 =====
void BgfxRenderer::Shutdown()
{
    if (bgfx::isValid(m_program))
    {
        bgfx::destroy(m_program);
        m_program = BGFX_INVALID_HANDLE;
    }

    if (bgfx::isValid(m_ibh))
    {
        bgfx::destroy(m_ibh);
        m_ibh = BGFX_INVALID_HANDLE;
    }

    if (bgfx::isValid(m_vbh))
    {
        bgfx::destroy(m_vbh);
        m_vbh = BGFX_INVALID_HANDLE;
    }

    bgfx::shutdown();
}
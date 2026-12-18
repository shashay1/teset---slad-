// Fabulous Poser: draws the interaction points and the cursor over the finished frame (in the swap chain's
// Present, before the frame goes out). Soft glowing discs from one small shader pair (Overlay.hlsl, compiled by fxc at
// build time into OverlayVS.h / OverlayPS.h - nothing is compiled in the game).
//
// Everything the draw touches is saved first and put back after (the way Dear ImGui's DX11 backend does it): render
// targets, viewports, scissors, rasterizer / blend / depth states, input layout, topology, the vertex and index
// buffers, the VS / PS / GS / HS / DS shaders and the VS constant buffer - so the game, Community Shaders, ENB or any
// other overlay never finds its device state changed.
#pragma once

#include <d3d11.h>
#include <dxgi.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include "OverlayPS.h"
#include "OverlayVS.h"

namespace SP
{
    struct OverlayItem
    {
        float x = 0, y = 0, r = 8;           // centre and core radius in pixels
        float rgb[3]{ 1, 1, 1 };
        float coreA = 0.3f, glowA = 0.3f;    // the point's body / its halo
        float ringR = 0.0f, ringA = 0.0f;    // white rim (uv radius, alpha), 0 = none
        float dotA = 0.0f;                   // white centre dot (a locked point)
        float ringW = 0.06f, outlineA = 0.0f;
    };

    struct OverlayFrame
    {
        std::vector<OverlayItem> items;
        float                    fade = 1.0f;   // whole overlay alpha (fade in / out)
    };

    class OverlayRenderer
    {
    public:
        ~OverlayRenderer() { Release(); }

        bool Ready() const { return vs_ && ps_; }
        ID3D11Device* Device() const { return device_; }

        bool Init(ID3D11Device* a_device)
        {
            Release();
            if (!a_device) return false;
            device_ = a_device;
            device_->AddRef();
            if (FAILED(device_->CreateVertexShader(g_OverlayVS, sizeof(g_OverlayVS), nullptr, &vs_))) return Fail();
            if (FAILED(device_->CreatePixelShader(g_OverlayPS, sizeof(g_OverlayPS), nullptr, &ps_))) return Fail();
            const D3D11_INPUT_ELEMENT_DESC layout[] = {
                { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            };
            if (FAILED(device_->CreateInputLayout(layout, 5, g_OverlayVS, sizeof(g_OverlayVS), &layout_))) return Fail();
            D3D11_BUFFER_DESC vb{};
            vb.ByteWidth = UINT(sizeof(Vertex) * 6 * kMaxItems);
            vb.Usage = D3D11_USAGE_DYNAMIC;
            vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device_->CreateBuffer(&vb, nullptr, &vb_))) return Fail();
            D3D11_BUFFER_DESC cb{};
            cb.ByteWidth = 16;
            cb.Usage = D3D11_USAGE_DYNAMIC;
            cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(device_->CreateBuffer(&cb, nullptr, &cb_))) return Fail();
            D3D11_BLEND_DESC bd{};
            bd.RenderTarget[0].BlendEnable = TRUE;
            bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;   // premultiplied
            bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
            bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
            bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
            if (FAILED(device_->CreateBlendState(&bd, &blend_))) return Fail();
            D3D11_RASTERIZER_DESC rd{};
            rd.FillMode = D3D11_FILL_SOLID;
            rd.CullMode = D3D11_CULL_NONE;
            rd.DepthClipEnable = TRUE;
            if (FAILED(device_->CreateRasterizerState(&rd, &raster_))) return Fail();
            D3D11_DEPTH_STENCIL_DESC dd{};
            dd.DepthEnable = FALSE;
            dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            dd.StencilEnable = FALSE;
            if (FAILED(device_->CreateDepthStencilState(&dd, &depth_))) return Fail();
            return true;
        }

        void Release()
        {
            auto rel = [](auto*& p) {
                if (p) p->Release(), p = nullptr;
            };
            rel(vs_), rel(ps_), rel(layout_), rel(vb_), rel(cb_), rel(blend_), rel(raster_), rel(depth_), rel(device_);
        }

        // draws a_frame onto a_rtv (a_width x a_height); false = nothing drawn (not ready / nothing to draw)
        bool Draw(ID3D11DeviceContext* a_ctx, ID3D11RenderTargetView* a_rtv, std::uint32_t a_width, std::uint32_t a_height, const OverlayFrame& a_frame)
        {
            if (!Ready() || !a_ctx || !a_rtv || a_frame.items.empty() || a_frame.fade <= 0.0f || !a_width || !a_height) return false;
            // vertices
            D3D11_MAPPED_SUBRESOURCE m{};
            if (FAILED(a_ctx->Map(vb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
            auto*       v = static_cast<Vertex*>(m.pData);
            std::size_t n = 0;
            for (const auto& it : a_frame.items) {
                if (n >= kMaxItems) break;
                const float R = it.r * 2.0f;   // the quad reaches out to the end of the glow (core = half of it)
                const float corner[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
                for (int k = 0; k < 6; ++k) {
                    Vertex& q = v[n * 6 + k];
                    q.pos[0] = it.x + corner[k][0] * R, q.pos[1] = it.y + corner[k][1] * R;
                    q.uv[0] = corner[k][0], q.uv[1] = corner[k][1];
                    q.color[0] = it.rgb[0], q.color[1] = it.rgb[1], q.color[2] = it.rgb[2], q.color[3] = a_frame.fade;
                    q.shape[0] = it.coreA, q.shape[1] = it.glowA, q.shape[2] = it.ringR, q.shape[3] = it.ringA;
                    q.extra[0] = it.dotA, q.extra[1] = it.ringW, q.extra[2] = it.outlineA, q.extra[3] = 0.5f;
                }
                ++n;
            }
            a_ctx->Unmap(vb_, 0);
            if (FAILED(a_ctx->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
            const float screen[4] = { 2.0f / float(a_width), 2.0f / float(a_height), 0.0f, 0.0f };
            std::memcpy(m.pData, screen, sizeof screen);
            a_ctx->Unmap(cb_, 0);

            Backup b;
            b.Save(a_ctx);
            D3D11_VIEWPORT vp{ 0.0f, 0.0f, float(a_width), float(a_height), 0.0f, 1.0f };
            a_ctx->RSSetViewports(1, &vp);
            a_ctx->RSSetState(raster_);
            a_ctx->OMSetRenderTargets(1, &a_rtv, nullptr);
            const float factor[4] = { 0, 0, 0, 0 };
            a_ctx->OMSetBlendState(blend_, factor, 0xFFFFFFFF);
            a_ctx->OMSetDepthStencilState(depth_, 0);
            a_ctx->IASetInputLayout(layout_);
            a_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            const UINT stride = sizeof(Vertex), offset = 0;
            a_ctx->IASetVertexBuffers(0, 1, &vb_, &stride, &offset);
            a_ctx->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
            a_ctx->VSSetShader(vs_, nullptr, 0);
            a_ctx->VSSetConstantBuffers(0, 1, &cb_);
            a_ctx->PSSetShader(ps_, nullptr, 0);
            a_ctx->GSSetShader(nullptr, nullptr, 0);
            a_ctx->HSSetShader(nullptr, nullptr, 0);
            a_ctx->DSSetShader(nullptr, nullptr, 0);
            a_ctx->Draw(UINT(n * 6), 0);
            b.Restore(a_ctx);
            return true;
        }

    private:
        static constexpr std::size_t kMaxItems = 512;

        struct Vertex
        {
            float pos[2], uv[2], color[4], shape[4], extra[4];
        };
        static_assert(sizeof(Vertex) == 64);

        // what the draw changes, saved and put back (references held by the Get calls are released on restore)
        struct Backup
        {
            ID3D11RenderTargetView*   rtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
            ID3D11DepthStencilView*   dsv = nullptr;
            UINT                      nvp = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE, nsc = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
            D3D11_VIEWPORT            vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            D3D11_RECT                sc[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            ID3D11RasterizerState*    rs = nullptr;
            ID3D11BlendState*         bs = nullptr;
            FLOAT                     bf[4]{};
            UINT                      mask = 0;
            ID3D11DepthStencilState*  ds = nullptr;
            UINT                      ref = 0;
            ID3D11InputLayout*        il = nullptr;
            D3D11_PRIMITIVE_TOPOLOGY  topo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
            ID3D11Buffer*             vb = nullptr;
            UINT                      vbStride = 0, vbOffset = 0;
            ID3D11Buffer*             ib = nullptr;
            DXGI_FORMAT               ibFormat = DXGI_FORMAT_UNKNOWN;
            UINT                      ibOffset = 0;
            ID3D11VertexShader*       vs = nullptr;
            ID3D11PixelShader*        ps = nullptr;
            ID3D11GeometryShader*     gs = nullptr;
            ID3D11HullShader*         hs = nullptr;
            ID3D11DomainShader*       dsh = nullptr;
            ID3D11ClassInstance*      vsI[256]{};
            ID3D11ClassInstance*      psI[256]{};
            ID3D11ClassInstance*      gsI[256]{};
            ID3D11ClassInstance*      hsI[256]{};
            ID3D11ClassInstance*      dsI[256]{};
            UINT                      vsN = 256, psN = 256, gsN = 256, hsN = 256, dsN = 256;
            ID3D11Buffer*             vsCB = nullptr;

            void Save(ID3D11DeviceContext* c)
            {
                c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtv, &dsv);
                c->RSGetViewports(&nvp, vp);
                c->RSGetScissorRects(&nsc, sc);
                c->RSGetState(&rs);
                c->OMGetBlendState(&bs, bf, &mask);
                c->OMGetDepthStencilState(&ds, &ref);
                c->IAGetInputLayout(&il);
                c->IAGetPrimitiveTopology(&topo);
                c->IAGetVertexBuffers(0, 1, &vb, &vbStride, &vbOffset);
                c->IAGetIndexBuffer(&ib, &ibFormat, &ibOffset);
                c->VSGetShader(&vs, vsI, &vsN);
                c->PSGetShader(&ps, psI, &psN);
                c->GSGetShader(&gs, gsI, &gsN);
                c->HSGetShader(&hs, hsI, &hsN);
                c->DSGetShader(&dsh, dsI, &dsN);
                c->VSGetConstantBuffers(0, 1, &vsCB);
            }
            void Restore(ID3D11DeviceContext* c)
            {
                c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtv, dsv);
                c->RSSetViewports(nvp, vp);
                c->RSSetScissorRects(nsc, sc);
                c->RSSetState(rs);
                c->OMSetBlendState(bs, bf, mask);
                c->OMSetDepthStencilState(ds, ref);
                c->IASetInputLayout(il);
                c->IASetPrimitiveTopology(topo);
                c->IASetVertexBuffers(0, 1, &vb, &vbStride, &vbOffset);
                c->IASetIndexBuffer(ib, ibFormat, ibOffset);
                c->VSSetShader(vs, vsI, vsN);
                c->PSSetShader(ps, psI, psN);
                c->GSSetShader(gs, gsI, gsN);
                c->HSSetShader(hs, hsI, hsN);
                c->DSSetShader(dsh, dsI, dsN);
                c->VSSetConstantBuffers(0, 1, &vsCB);
                auto rel = [](auto*& p) {
                    if (p) p->Release(), p = nullptr;
                };
                for (auto*& r : rtv) rel(r);
                rel(dsv), rel(rs), rel(bs), rel(ds), rel(il), rel(vb), rel(ib), rel(vs), rel(ps), rel(gs), rel(hs), rel(dsh), rel(vsCB);
                for (UINT i = 0; i < vsN; ++i) rel(vsI[i]);
                for (UINT i = 0; i < psN; ++i) rel(psI[i]);
                for (UINT i = 0; i < gsN; ++i) rel(gsI[i]);
                for (UINT i = 0; i < hsN; ++i) rel(hsI[i]);
                for (UINT i = 0; i < dsN; ++i) rel(dsI[i]);
            }
        };

        bool Fail()
        {
            Release();
            return false;
        }

        ID3D11Device*            device_ = nullptr;
        ID3D11VertexShader*      vs_ = nullptr;
        ID3D11PixelShader*       ps_ = nullptr;
        ID3D11InputLayout*       layout_ = nullptr;
        ID3D11Buffer*            vb_ = nullptr;
        ID3D11Buffer*            cb_ = nullptr;
        ID3D11BlendState*        blend_ = nullptr;
        ID3D11RasterizerState*   raster_ = nullptr;
        ID3D11DepthStencilState* depth_ = nullptr;
    };

    // a typeless back buffer needs a typed view (the typed formats are their own view format)
    inline DXGI_FORMAT TypedViewFormat(DXGI_FORMAT a_format)
    {
        switch (a_format) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS:
            return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS:
            return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default:
            return a_format;
        }
    }

    // what drawing over a swap chain's back buffer came to
    enum class SwapDraw
    {
        kDrawn,
        kNothing,      // nothing to draw this frame (fading in from 0 / no items)
        kNoBuffer,     // GetBuffer failed (info.hr)
        kNoDevice,     // the back buffer has no device
        kNoRenderer,   // the renderer couldn't be made on the device
        kNoView,       // no render target view on the back buffer (info.hr)
    };
    struct SwapDrawInfo
    {
        UINT        width = 0, height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        HRESULT     hr = S_OK;
        bool        madeRenderer = false;   // the renderer was (re)made on this call
    };

    // a_frame over the swap chain's current back buffer - called in Present, before the frame goes out, on the
    // thread the frame is presented on. The renderer is (re)made on the back buffer's device when it has none yet or
    // the device changed. Every reference taken is released before returning.
    inline SwapDraw DrawOnSwapChain(OverlayRenderer& a_ren, IDXGISwapChain* a_sc, const OverlayFrame& a_frame, SwapDrawInfo& a_info)
    {
        ID3D11Texture2D* back = nullptr;
        a_info.hr = a_sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back));
        if (FAILED(a_info.hr) || !back) return SwapDraw::kNoBuffer;
        D3D11_TEXTURE2D_DESC desc{};
        back->GetDesc(&desc);
        a_info.width = desc.Width, a_info.height = desc.Height, a_info.format = desc.Format;
        ID3D11Device* dev = nullptr;
        back->GetDevice(&dev);
        if (!dev) {
            back->Release();
            return SwapDraw::kNoDevice;
        }
        if (!a_ren.Ready() || a_ren.Device() != dev) {
            if (!a_ren.Init(dev)) {
                dev->Release(), back->Release();
                return SwapDraw::kNoRenderer;
            }
            a_info.madeRenderer = true;
        }
        SwapDraw                      result = SwapDraw::kNothing;
        D3D11_RENDER_TARGET_VIEW_DESC rd{};
        rd.ViewDimension = desc.SampleDesc.Count > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
        rd.Format = TypedViewFormat(desc.Format);
        ID3D11RenderTargetView* rtv = nullptr;
        a_info.hr = dev->CreateRenderTargetView(back, &rd, &rtv);
        if (SUCCEEDED(a_info.hr) && rtv) {
            ID3D11DeviceContext* ctx = nullptr;
            dev->GetImmediateContext(&ctx);
            if (ctx) {
                if (a_ren.Draw(ctx, rtv, desc.Width, desc.Height, a_frame)) result = SwapDraw::kDrawn;
                ctx->Release();
            }
            rtv->Release();
        } else {
            result = SwapDraw::kNoView;
        }
        dev->Release();
        back->Release();
        return result;
    }
}

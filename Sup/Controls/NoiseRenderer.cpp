//
// NoiseRenderer.cpp
//

#include "pch.h"
#include "Controls\NoiseRenderer.h"

#include <string.h>

#include <thread>

#include <d3d11_2.h>
#include <wrl\client.h>

#include "Data\noisemath.h"

namespace
{
#include "Controls\NoiseVs.h"
#include "Controls\NoisePs.h"
}

using namespace Sup::Controls;
using namespace Sup::Services;

using Microsoft::WRL::ComPtr;
using namespace Windows::UI::Core;

namespace
{
	// The shader's cbuffer Frame (Noise.hlsl): 11 float4, 176 bytes.
	struct Constants
	{
		float size[4];    // buffer w, h; field time; circle edge
		float circle[4];  // centre x, y; radius
		float mix[4];
		float a[16];
		float b[16];
	};

	const float kEdge = 1.5f;      // smoothed circle edge, buffer pixels
	const float kVertices[6] = { -1.0f, -1.0f, -1.0f, 3.0f, 3.0f, -1.0f };  // one triangle over the buffer
}

NoiseRenderer::NoiseRenderer(CoreDispatcher^ dispatcher, std::function<void(IDXGISwapChain1 *)> attach,
	std::function<void()> failed)
	: _dispatcher(dispatcher), _attach(attach), _failed(failed), _generation(0), _trim(false),
	  _activeGen(0), _stoppingGen(0)
{
	_params.width = _params.height = 0;
	_params.scaleX = _params.scaleY = 1;
	memcpy(_params.fromPalette, sup::data::kSupPalette, sizeof(_params.fromPalette));
	memcpy(_params.toPalette, sup::data::kSupPalette, sizeof(_params.toPalette));
	_params.paletteAt = -1;
	_params.centerX = _params.centerY = 0;
	_params.revealAt = -1;
	_params.full = false;
	_params.closing = false;
	QueryPerformanceFrequency(&_frequency);
	QueryPerformanceCounter(&_epoch);
}

double NoiseRenderer::Now() const
{
	// Not std::chrono::steady_clock: MSVC 2013's is the system clock.
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return double(now.QuadPart - _epoch.QuadPart) / double(_frequency.QuadPart);
}

void NoiseRenderer::Post(std::function<void()> fn)
{
	_dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([fn]() { fn(); }));
}

void NoiseRenderer::Start()
{
	const uint64_t generation = ++_generation;
	_trim = false;
	_activeGen = generation;
	std::shared_ptr<NoiseRenderer> self = shared_from_this();
	std::thread([self, generation]()
	{
		try
		{
			self->Run(generation);
		}
		catch (...)
		{
			// Nothing may escape a thread (std::terminate); the panel stays as it was.
		}
		self->Post([self, generation]() { self->OnExit(generation); });
	}).detach();
}

void NoiseRenderer::Stop(bool trim, std::function<void()> done)
{
	if (_activeGen == 0)
	{
		if (done)
		{
			done();
		}
		return;
	}
	_trim = trim;
	_stoppingGen = _activeGen;
	_stopped = done;
	_activeGen = 0;
	++_generation;
}

void NoiseRenderer::OnExit(uint64_t generation)
{
	if (generation == _activeGen)
	{
		_activeGen = 0;  // it ended by itself (no device)
	}
	if (generation == _stoppingGen)
	{
		_stoppingGen = 0;
		std::function<void()> done = _stopped;
		_stopped = nullptr;
		if (done)
		{
			done();
		}
	}
}

void NoiseRenderer::SetSize(float width, float height, float scaleX, float scaleY)
{
	SrwGuard guard(_lock);
	_params.width = width;
	_params.height = height;
	_params.scaleX = scaleX > 0 ? scaleX : 1;
	_params.scaleY = scaleY > 0 ? scaleY : 1;
}

void NoiseRenderer::SetPalette(const uint32_t rgb[4], bool animate)
{
	SrwGuard guard(_lock);
	if (memcmp(rgb, _params.toPalette, sizeof(_params.toPalette)) == 0)
	{
		return;
	}
	memcpy(_params.fromPalette, _params.toPalette, sizeof(_params.fromPalette));
	memcpy(_params.toPalette, rgb, sizeof(_params.toPalette));
	_params.paletteAt = animate ? Now() : -1;
}

void NoiseRenderer::Reveal(float centerX, float centerY)
{
	SrwGuard guard(_lock);
	_params.centerX = centerX;
	_params.centerY = centerY;
	_params.revealAt = Now();
	_params.full = false;
	_params.closing = false;
}

void NoiseRenderer::Conceal(float centerX, float centerY)
{
	SrwGuard guard(_lock);
	_params.centerX = centerX;
	_params.centerY = centerY;
	_params.revealAt = Now();
	_params.full = false;
	_params.closing = true;
}

void NoiseRenderer::ShowAll()
{
	SrwGuard guard(_lock);
	_params.full = true;
	_params.revealAt = -1;
}

void NoiseRenderer::HideAll()
{
	SrwGuard guard(_lock);
	_params.full = false;
	_params.revealAt = -1;
}

void NoiseRenderer::Run(uint64_t generation)
{
	bool attachedOnce = false;
	while (_generation == generation)  // one pass per device; again after a device loss
	{
		ComPtr<ID3D11Device> device;
		ComPtr<ID3D11DeviceContext> context;
		const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_9_3 };
		if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
			levels, 1, D3D11_SDK_VERSION, &device, nullptr, &context)))
		{
			if (!attachedOnce)
			{
				Post(_failed);
			}
			return;
		}
		ComPtr<IDXGIDevice1> dxgiDevice;
		ComPtr<IDXGIAdapter> adapter;
		ComPtr<IDXGIFactory2> factory;
		ComPtr<ID3D11VertexShader> vs;
		ComPtr<ID3D11PixelShader> ps;
		ComPtr<ID3D11InputLayout> layout;
		ComPtr<ID3D11Buffer> vertices;
		ComPtr<ID3D11Buffer> constants;
		const D3D11_INPUT_ELEMENT_DESC input[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		};
		D3D11_BUFFER_DESC vbDesc = { sizeof kVertices, D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
		D3D11_SUBRESOURCE_DATA vbData = { kVertices, 0, 0 };
		D3D11_BUFFER_DESC cbDesc = { sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER,
			D3D11_CPU_ACCESS_WRITE, 0, 0 };
		if (FAILED(device.As(&dxgiDevice)) || FAILED(dxgiDevice->GetAdapter(&adapter)) ||
			FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))) ||
			FAILED(device->CreateVertexShader(g_noiseVs, sizeof g_noiseVs, nullptr, &vs)) ||
			FAILED(device->CreatePixelShader(g_noisePs, sizeof g_noisePs, nullptr, &ps)) ||
			FAILED(device->CreateInputLayout(input, 1, g_noiseVs, sizeof g_noiseVs, &layout)) ||
			FAILED(device->CreateBuffer(&vbDesc, &vbData, &vertices)) ||
			FAILED(device->CreateBuffer(&cbDesc, nullptr, &constants)))
		{
			if (!attachedOnce)
			{
				Post(_failed);
			}
			return;
		}
		// The thread runs on its own; a little below the UI's priority.
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

		ComPtr<IDXGISwapChain1> swap;
		ComPtr<ID3D11RenderTargetView> target;
		sup::data::FramePacer pacer;  // a new device starts at 60 again
		double presented = -1;        // when the last Present returned
		UINT bufferW = 0, bufferH = 0;
		float scaleX = 0, scaleY = 0;
		bool lost = false;
		while (_generation == generation && !lost)
		{
			Params p;
			{
				SrwGuard guard(_lock);
				p = _params;
			}
			if (p.width <= 0 || p.height <= 0)
			{
				Sleep(33);  // not laid out yet
				continue;
			}
			const UINT w = static_cast<UINT>(p.width * p.scaleX / 2 + 0.5f) > 0 ? static_cast<UINT>(p.width * p.scaleX / 2 + 0.5f) : 1;
			const UINT h = static_cast<UINT>(p.height * p.scaleY / 2 + 0.5f) > 0 ? static_cast<UINT>(p.height * p.scaleY / 2 + 0.5f) : 1;
			if (!swap)
			{
				DXGI_SWAP_CHAIN_DESC1 desc = {};
				desc.Width = w;
				desc.Height = h;
				desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
				desc.SampleDesc.Count = 1;
				desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
				desc.BufferCount = 2;
				desc.Scaling = DXGI_SCALING_STRETCH;
				desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
				desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
				if (FAILED(factory->CreateSwapChainForComposition(device.Get(), &desc, nullptr, &swap)))
				{
					if (!attachedOnce)
					{
						Post(_failed);
					}
					return;
				}
				bufferW = w;
				bufferH = h;
				scaleX = scaleY = 0;
				std::function<void(IDXGISwapChain1 *)> attach = _attach;
				ComPtr<IDXGISwapChain1> handed = swap;
				Post([attach, handed]() { attach(handed.Get()); });
				attachedOnce = true;
			}
			else if (w != bufferW || h != bufferH)
			{
				context->OMSetRenderTargets(0, nullptr, nullptr);
				target.Reset();
				if (FAILED(swap->ResizeBuffers(2, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, 0)))
				{
					lost = true;
					continue;
				}
				bufferW = w;
				bufferH = h;
			}
			if (p.scaleX != scaleX || p.scaleY != scaleY)
			{
				// Half-size buffer: two DIPs a pixel at composition scale 1.
				ComPtr<IDXGISwapChain2> swap2;
				if (SUCCEEDED(swap.As(&swap2)))
				{
					DXGI_MATRIX_3X2_F m = { 2.0f / p.scaleX, 0, 0, 2.0f / p.scaleY, 0, 0 };
					swap2->SetMatrixTransform(&m);
				}
				scaleX = p.scaleX;
				scaleY = p.scaleY;
			}
			if (!target)
			{
				ComPtr<ID3D11Texture2D> back;
				if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&back))) ||
					FAILED(device->CreateRenderTargetView(back.Get(), nullptr, &target)))
				{
					lost = true;
					continue;
				}
			}

			const double now = Now();
			const float cx = p.centerX * p.scaleX / 2, cy = p.centerY * p.scaleY / 2;
			const float outer = sup::data::farCorner(cx, cy, float(bufferW), float(bufferH)) + 2 * kEdge;
			Constants c = {};
			c.size[0] = float(bufferW);
			c.size[1] = float(bufferH);
			c.size[2] = float(sup::data::fieldTime(now));
			c.size[3] = kEdge;
			c.circle[0] = cx;
			c.circle[1] = cy;
			c.circle[2] = p.full ? outer : p.revealAt < 0 ? 0
				: p.closing ? sup::data::concealRadius(now - p.revealAt, outer)
				: sup::data::revealRadius(now - p.revealAt, outer);
			c.mix[0] = p.paletteAt < 0 ? 1.0f : sup::data::paletteMix(now - p.paletteAt);
			sup::data::paletteFloats(p.fromPalette, c.a);
			sup::data::paletteFloats(p.toPalette, c.b);
			D3D11_MAPPED_SUBRESOURCE mapped;
			if (SUCCEEDED(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
			{
				memcpy(mapped.pData, &c, sizeof c);
				context->Unmap(constants.Get(), 0);
			}

			const UINT stride = 2 * sizeof(float), offset = 0;
			ID3D11Buffer *vb = vertices.Get();
			ID3D11Buffer *cb = constants.Get();
			ID3D11RenderTargetView *rtv = target.Get();
			D3D11_VIEWPORT viewport = { 0, 0, float(bufferW), float(bufferH), 0, 1 };
			context->IASetInputLayout(layout.Get());
			context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
			context->VSSetShader(vs.Get(), nullptr, 0);
			context->PSSetShader(ps.Get(), nullptr, 0);
			context->PSSetConstantBuffers(0, 1, &cb);
			context->RSSetViewports(1, &viewport);
			context->OMSetRenderTargets(1, &rtv, nullptr);
			context->Draw(3, 0);

			const HRESULT hr = swap->Present(pacer.interval(), 0);
			if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
			{
				lost = true;
			}
			const double returned = Now();
			if (presented >= 0)
			{
				pacer.frame(returned - presented);
			}
			presented = returned;
		}
		if (!lost)
		{
			// Superseded: let go of the GPU's memory before the app is frozen.
			if (_trim)
			{
				context->ClearState();
				ComPtr<IDXGIDevice3> device3;
				if (SUCCEEDED(device.As(&device3)))
				{
					device3->Trim();
				}
			}
			return;
		}
	}
}

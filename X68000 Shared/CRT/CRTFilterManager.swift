//
//  CRTFilterManager.swift
//  X68000 Shared
//
//  Manages the SKShader on the emulator screen sprite.
//
//  iOS: the shader is always attached. Besides the CRT scanlines and the superimpose
//  luma key, it scales the screen with "sharp bilinear" sampling so every X68000 dot
//  gets the same width on the display. Plain nearest-neighbour at a non-integer scale
//  makes some dots one device pixel wider than others, which turns 1-dot dither
//  patterns into moire. The chromatic-aberration R/B overlays get the same sampling.
//
//  macOS: unchanged. The shader (luma key only) is attached only while the CRT effect
//  or superimpose is on, and scanlines come from GameScene's overlay texture.
//

import Foundation
import SpriteKit
import simd

final class CRTFilterManager {
    private weak var node: SKSpriteNode?
    private var shader: SKShader?
    private var prevTexture: SKTexture?
    private var time: Float = 0.0
    private var uniforms: [String: SKUniform] = [:]
    private(set) var preset: CRTPreset = .off
    private(set) var settings: CRTSettings = CRTPresets.settings(for: .off)
    // Superimpose (luma key) uniforms
    private var superEnabled: Float = 0.0
    private var superThreshold: Float = 0.03
    private var superSoftness: Float = 0.04
    private var superAlpha: Float = 1.0
    #if os(iOS)
    // Screen geometry for sharp-bilinear sampling
    private var sourceSize = vector_float2(1, 1)      // emulator screen in dots
    private var outputScale = vector_float2(1, 1)     // device pixels per dot, along the texture axes
    // Sharp-bilinear sampling only (no scanlines / luma key), for the chromatic R/B overlays
    private var overlayShader: SKShader?
    private let overlaySrcSize = SKUniform(name: "u_srcSize", vectorFloat2: vector_float2(1, 1))
    private let overlayOutScale = SKUniform(name: "u_outScale", vectorFloat2: vector_float2(1, 1))
    #endif

    // MARK: - Public API
    func attach(to node: SKSpriteNode) {
        self.node = node
        #if os(iOS)
        // Always attached: the sharp-bilinear scaling is needed even with CRT effects off.
        ensureShader()
        node.shader = shader
        applySettingsToUniforms()
        applyGeometryToUniforms()
        // Re-apply superimpose uniforms after shader creation
        applySuperimposeUniformsToShader()
        #else
        if settings.enabled || superEnabled > 0.0 {
            ensureShader()
            node.shader = shader
            // Re-apply superimpose uniforms after shader creation
            applySuperimposeUniformsToShader()
        } else {
            node.shader = nil
        }
        #endif
    }

    #if os(iOS)
    /// Gives a sprite that draws the emulator screen texture (the chromatic R/B overlays)
    /// the same sharp-bilinear sampling as the screen itself, without scanlines or luma key.
    func attachSharpSampling(to node: SKSpriteNode) {
        if overlayShader == nil {
            let s = SKShader(source: CRTFilterManager.overlayFragmentSource)
            s.uniforms = [overlaySrcSize, overlayOutScale]
            overlayShader = s
            applyGeometryToUniforms()
        }
        node.shader = overlayShader
    }
    #endif

    func detach() {
        node?.shader = nil
        shader = nil
        uniforms.removeAll()
        prevTexture = nil
        time = 0.0
    }

    func apply(preset: CRTPreset) {
        self.preset = preset
        let newSettings = CRTPresets.settings(for: preset)
        update(settings: newSettings)
    }

    func update(settings: CRTSettings) {
        self.settings = settings
        #if os(iOS)
        ensureShader()
        applySettingsToUniforms()
        guard let node = node else { return }
        node.shader = shader
        // Re-apply superimpose uniforms after shader update
        applySuperimposeUniformsToShader()
        #else
        guard let node = node else { return }
        if settings.enabled || superEnabled > 0.0 {
            ensureShader()
            node.shader = shader
            applySettingsToUniforms()
            // Re-apply superimpose uniforms after shader update
            applySuperimposeUniformsToShader()
        } else {
            node.shader = nil
        }
        #endif
    }

    #if os(iOS)
    /// Tells the shaders how big the emulator screen is and how many device pixels one dot
    /// covers on each texture axis. Cheap; call it whenever the layout may have changed.
    func setScreenGeometry(sourceSize: vector_float2, outputScale: vector_float2) {
        let src = simd_max(sourceSize, vector_float2(1, 1))
        let out = simd_max(outputScale, vector_float2(0.01, 0.01))
        if src == self.sourceSize && simd_distance(out, self.outputScale) < 0.0005 { return }
        self.sourceSize = src
        self.outputScale = out
        applyGeometryToUniforms()
    }
    #endif

    func frameDidUpdate(with currentTexture: SKTexture, resolution: vector_float2, dt: Float) {
        guard settings.enabled else { return }
        ensureShader()
        // No per-frame uniforms needed for basic transparency test
    }

    // MARK: - Shader and uniforms
    private func ensureShader() {
        if shader != nil { return }
        let source = CRTFilterManager.crtFragmentSource
        let s = SKShader(source: source)

        // Every uniform the source references must exist when the shader is compiled.
        var initialUniforms: [SKUniform] = [
            SKUniform(name: "u_superEnabled", float: superEnabled),
            SKUniform(name: "u_superThreshold", float: superThreshold),
            SKUniform(name: "u_superSoftness", float: superSoftness),
            SKUniform(name: "u_superAlpha", float: superAlpha),
        ]
        #if os(iOS)
        initialUniforms += [
            SKUniform(name: "u_srcSize", vectorFloat2: sourceSize),
            SKUniform(name: "u_outScale", vectorFloat2: outputScale),
            SKUniform(name: "u_scanlineIntensity", float: effectiveScanlineIntensity),
            SKUniform(name: "u_scanlinePitch", float: max(1.0, settings.scanlinePitch)),
        ]
        #endif

        s.uniforms = initialUniforms
        self.shader = s
        // Build local lookup
        uniforms.removeAll()
        for u in initialUniforms { uniforms[u.name] = u }
    }

    #if os(iOS)
    /// Matches the macOS scanline overlay: dark rows at alpha 140/255, overlay alpha = intensity * 0.8.
    private var effectiveScanlineIntensity: Float {
        guard settings.enabled else { return 0.0 }
        return max(0.0, min(1.0, settings.scanlineIntensity * 0.8)) * (140.0 / 255.0)
    }

    private func applyGeometryToUniforms() {
        setVec2("u_srcSize", sourceSize)
        setVec2("u_outScale", outputScale)
        overlaySrcSize.vectorFloat2Value = sourceSize
        overlayOutScale.vectorFloat2Value = outputScale
    }
    #endif

    private func applySettingsToUniforms() {
        #if os(iOS)
        setFloat("u_scanlineIntensity", effectiveScanlineIntensity)
        #else
        setFloat("u_scanlineIntensity", settings.scanlineIntensity)
        #endif
        setFloat("u_scanlinePitch", max(1.0, settings.scanlinePitch))
        setFloat("u_noiseIntensity", settings.noiseIntensity)
        setFloat("u_vignetteIntensity", settings.vignetteIntensity)
    }

    // Public: update superimpose uniforms
    func setSuperimpose(enabled: Bool, threshold: Float, softness: Float, alpha: Float) {
        let newEnabled: Float = enabled ? 1.0 : 0.0

        // Only log when values change significantly
        let significantChange = fabsf(newEnabled - superEnabled) > 0.1 ||
                               fabsf(threshold - superThreshold) > 0.001 ||
                               fabsf(softness - superSoftness) > 0.001 ||
                               fabsf(alpha - superAlpha) > 0.001

        if significantChange {
            print("DEBUG: CRTFilter setSuperimpose - enabled: \(newEnabled), threshold: \(threshold), softness: \(softness), alpha: \(alpha)")
        }

        superEnabled = newEnabled
        superThreshold = threshold
        superSoftness = softness
        superAlpha = alpha
        setFloat("u_superEnabled", superEnabled)
        setFloat("u_superThreshold", superThreshold)
        setFloat("u_superSoftness", superSoftness)
        setFloat("u_superAlpha", superAlpha)
    }


    // Public access to shader for superimpose mode
    func getShader() -> SKShader? {
        ensureShader()
        return shader
    }

    // Re-apply current superimpose uniforms to the shader (used after shader recreate)
    private func applySuperimposeUniformsToShader() {
        ensureShader()
        setFloat("u_superEnabled", superEnabled)
        setFloat("u_superThreshold", superThreshold)
        setFloat("u_superSoftness", superSoftness)
        setFloat("u_superAlpha", superAlpha)
    }

    private func setFloat(_ name: String, _ value: Float) {
        if let u = uniforms[name] { u.floatValue = value; return }
        let u = SKUniform(name: name, float: value)
        uniforms[name] = u
        shader?.addUniform(u)
    }

    private func setVec2(_ name: String, _ value: vector_float2) {
        if let u = uniforms[name] { u.vectorFloat2Value = value; return }
        let u = SKUniform(name: name, vectorFloat2: value)
        uniforms[name] = u
        shader?.addUniform(u)
    }

    private func setTexture(_ name: String, _ value: SKTexture?) {
        if let u = uniforms[name] {
            u.textureValue = value
            return
        }
        let u = SKUniform(name: name, texture: value)
        uniforms[name] = u
        shader?.addUniform(u)
    }

    // MARK: - Shader source
    #if os(iOS)
    // Sharp-bilinear sampling of u_texture.
    //
    // The screen texture stays .nearest (the persistence overlay shares it), so the
    // bilinear step is done by hand from four texel-centre taps, which nearest sampling
    // returns exactly. Inside each dot the colour is flat; only the last device pixel at a
    // dot's edge is blended with its neighbour, so every dot is drawn with the same width
    // whatever the (non-integer) scale is.
    //
    // A custom SKShader replaces SpriteKit's default shading, so the node alpha (the
    // powered-off dimming, the chromatic overlays' strength) is applied by hand through
    // v_color_mix.a.
    //
    // This is a block of statements pasted into each shader's main(), not a function:
    // SpriteKit's Metal translation does not let a helper function read uniforms or
    // u_texture. It leaves the sampled colour in `color` and the texel position in `texel`.
    private static let sharpBilinearSource = """
        vec2 src = max(u_srcSize, vec2(1.0));
        vec2 scale = max(u_outScale, vec2(1.0));
        vec2 texel = v_tex_coord * src;

        // Squeeze the interpolation into the outer 1/scale of each dot
        vec2 base = floor(texel);
        vec2 centerDist = texel - base - 0.5;
        vec2 region = 0.5 - 0.5 / scale;
        vec2 f = (centerDist - clamp(centerDist, -region, region)) * scale + 0.5;
        vec2 p = base + f - 0.5;            // position relative to texel centres
        vec2 i0 = floor(p);
        vec2 w = p - i0;
        vec2 d = 1.0 / src;
        vec2 uv0 = (i0 + 0.5) * d;
        vec2 uv1 = min(uv0 + d, vec2(1.0) - 0.5 * d);
        uv0 = max(uv0, 0.5 * d);
        vec4 c00 = texture2D(u_texture, uv0);
        vec4 c10 = texture2D(u_texture, vec2(uv1.x, uv0.y));
        vec4 c01 = texture2D(u_texture, vec2(uv0.x, uv1.y));
        vec4 c11 = texture2D(u_texture, uv1);
        vec4 color = mix(mix(c00, c10, w.x), mix(c01, c11, w.x), w.y);
    """

    // Screen: sharp-bilinear scaling + anti-aliased scanlines + luma-key transparency.
    static let crtFragmentSource = """
    void main() {
    \(sharpBilinearSource)

        // Scanlines: every other group of `pitch` source lines is darkened. The square wave
        // is box-filtered over one device pixel so its edges cannot beat against the display.
        float a = 1.0;
        if (u_superEnabled < 0.5 && u_scanlineIntensity > 0.001) {
            float pitch = max(u_scanlinePitch, 1.0);
            float x = texel.y / pitch;
            float fw = max(1.0 / (u_outScale.y * pitch), 0.0001);
            float x0 = x - 0.5 * fw;
            float x1 = x + 0.5 * fw;
            float F0 = floor(x0 * 0.5) + max(fract(x0 * 0.5) * 2.0 - 1.0, 0.0);
            float F1 = floor(x1 * 0.5) + max(fract(x1 * 0.5) * 2.0 - 1.0, 0.0);
            float dark = clamp((F1 - F0) / fw, 0.0, 1.0);
            color.rgb *= 1.0 - u_scanlineIntensity * dark;
        }

        // Luma-key based transparency
        if (u_superEnabled >= 0.5) {
            float luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
            float k = smoothstep(u_superThreshold, u_superThreshold + u_superSoftness, luma);
            a = clamp(u_superAlpha, 0.0, 1.0) * k;
        }

        gl_FragColor = vec4(color.rgb, a) * v_color_mix.a;
    }
    """

    // Chromatic R/B overlays: the same sampling, nothing else.
    static let overlayFragmentSource = """
    void main() {
    \(sharpBilinearSource)
        gl_FragColor = color * v_color_mix.a;
    }
    """
    #else
    // Luma-key transparency shader with smooth transitions - SpriteKit compatible
    static let crtFragmentSource = """
    void main() {
        vec4 color = texture2D(u_texture, v_tex_coord);

        // Luma-key based transparency
        float a = 1.0;
        if (u_superEnabled >= 0.5) {
            float luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
            float k = smoothstep(u_superThreshold, u_superThreshold + u_superSoftness, luma);
            a = clamp(u_superAlpha, 0.0, 1.0) * k;
        }

        gl_FragColor = vec4(color.rgb, a);
    }
    """
    #endif
}

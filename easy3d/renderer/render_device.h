/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering 3D data.
 *      Journal of Open Source Software, 6(64), 3255, 2021.
 * ------------------------------------------------------------------
 *
 * Easy3D is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License Version 3
 * as published by the Free Software Foundation.
 *
 * Easy3D is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 \endcond */


#ifndef EASY3D_RENDERER_RENDER_DEVICE_H
#define EASY3D_RENDERER_RENDER_DEVICE_H

#include <easy3d/core/types.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace easy3d {
    namespace graphics {

        /// Rendering implementation selected when Easy3D was built.
        enum class Backend { opengl, vulkan };

        /// Primitive descriptions deliberately contain no OpenGL or Vulkan handles.
        enum class Topology { triangles, lines, points };

        /**
         * \brief Immutable point positions in draw order, mapped to original source slots.
         * \details Both backend adapters consume CPU-backed snapshots supplied by the
         * caller or host. Deleted or otherwise nonfinite positions are retained and
         * skipped during selection. Devices cache the position resource independently
         * of vertex attributes and transforms.
         */
        class PointData {
        public:
            /**
             * \brief Create a point-data snapshot.
             * \param positions Point centers in draw/instance order.
             * \param source_ids Original source slots corresponding to each point.
             *        An empty vector indicates identity ordering.
             * \param source_count Number of original source slots, including absent slots.
             */
            explicit PointData(std::vector<vec3> positions,
                               std::vector<std::uint32_t> source_ids = {},
                               std::uint32_t source_count = 0);
            /// Destroy the point-data snapshot.
            virtual ~PointData() = default;
            /// Copy assignment is disabled; snapshots are shared by const ownership.
            PointData &operator=(const PointData &) = delete;
            /// Return positions in draw/instance order.
            /// \return Point centers in draw/instance order.
            const std::vector<vec3> &positions() const {
                return positions_;
            }
            /// Return the original source slot for each position, or an empty vector for identity order.
            /// \return Original source slots, or an empty vector for identity ordering.
            const std::vector<std::uint32_t> &source_ids() const {
                return source_ids_;
            }
            /// Return the number of source slots represented by this snapshot.
            /// \return Number of original source slots.
            std::uint32_t source_count() const {
                return source_count_;
            }

        private:
            std::vector<vec3> positions_;
            std::vector<std::uint32_t> source_ids_;
            std::uint32_t source_count_;
        };

        /// Per-vertex data consumed by a draw command.
        struct Vertex {
            /// Position in geometry-local coordinates.
            vec3 position;
            /// Surface normal.
            vec3 normal = vec3(0, 0, 1);
            /// RGBA vertex color.
            vec4 color = vec4(1, 1, 1, 1);
            /// Texture coordinate.
            vec2 texcoord = vec2(0, 0);
            /// RGB highlight tint and mix strength in [0,1], applied after texture and
            /// lighting. Renderers compose the drawable's per-primitive highlight mask and
            /// its selection into the strength. Set consistently on a primitive's corners;
            /// overlays ignore it.
            vec4 highlight = vec4(0);
        };

        /**
         * \brief Immutable geometry snapshot submitted to a RenderDevice.
         * \details Constructor inputs are copied, so temporaries and subsequent model
         * edits are safe. Updating geometry creates a new snapshot.
         */
        class Geometry {
        public:
            /**
             * \brief Create a geometry snapshot.
             * \param vertices Per-vertex positions and attributes.
             * \param indices Optional indices into vertices.
             * \param topology Primitive topology.
             * \param primitive_ids Optional per-primitive picking IDs.
             * \param point_data Optional point positions and source-slot mapping.
             */
            Geometry(std::vector<Vertex> vertices,
                     std::vector<std::uint32_t> indices = {},
                     Topology topology = Topology::triangles,
                     std::vector<std::uint32_t> primitive_ids = {},
                     std::shared_ptr<const PointData> point_data = {});
            /// Return the vertex data.
            /// \return Vertex positions and attributes.
            const std::vector<Vertex> &vertices() const {
                return vertices_;
            }
            /// Return indices, or an empty vector for non-indexed geometry.
            /// \return Indices, or an empty vector for non-indexed geometry.
            const std::vector<std::uint32_t> &indices() const {
                return indices_;
            }
            /// Return per-primitive IDs, if supplied.
            /// \return Per-primitive picking IDs, if supplied.
            const std::vector<std::uint32_t> &primitive_ids() const {
                return primitive_ids_;
            }
            /// Return the geometry topology.
            /// \return Primitive topology.
            Topology topology() const {
                return topology_;
            }
            /// Return associated point data, if present.
            /// \return Associated point snapshot, or an empty pointer.
            const std::shared_ptr<const PointData> &point_data() const {
                return point_data_;
            }

        private:
            const std::vector<Vertex> vertices_;
            const std::vector<std::uint32_t> indices_;
            const Topology topology_;
            const std::vector<std::uint32_t> primitive_ids_;
            std::shared_ptr<const PointData> point_data_;
        };

        enum class TextureWrap { clamp_to_edge, repeat };
        enum class TextureFilter { nearest, linear };

        /// Texture addressing and filtering configuration.
        struct Sampler {
            /// Addressing mode for texture coordinates outside the image.
            TextureWrap wrap = TextureWrap::clamp_to_edge;
            /// Interpolation used when sampling between texels.
            TextureFilter filter = TextureFilter::nearest;
        };

        /// Immutable RGBA8 image with explicit sampler state.
        class Image {
        public:
            /**
             * \brief Create an RGBA8 image snapshot.
             * \param width Image width in pixels.
             * \param height Image height in pixels.
             * \param rgba Tightly packed pixels, with the top row first.
             * \param sampler Texture addressing and filtering options.
             * \details No implicit global image-loader flip state is used.
             */
            Image(std::uint32_t width, std::uint32_t height, std::vector<unsigned char> rgba, Sampler sampler = {});
            /// Return image width in pixels.
            /// \return Image width in pixels.
            std::uint32_t width() const {
                return width_;
            }
            /// Return image height in pixels.
            /// \return Image height in pixels.
            std::uint32_t height() const {
                return height_;
            }
            /// Return tightly packed RGBA8 data, with the top row first.
            /// \return Tightly packed RGBA8 pixels, top row first.
            const std::vector<unsigned char> &rgba() const {
                return rgba_;
            }
            /// Return the image sampler settings.
            /// \return Texture addressing and filtering options.
            const Sampler &sampler() const {
                return sampler_;
            }

        private:
            const std::uint32_t width_, height_;
            const std::vector<unsigned char> rgba_;
            const Sampler sampler_;
        };

        /**
         * \brief Symmetric 3x3 world-space covariance stored as six unique entries.
         * \details The matrix is [[xx, xy, xz], [xy, yy, yz], [xz, yz, zz]].
         */
        struct SplatCovariance {
            float xx = 0.0f; ///< Covariance entry (0, 0).
            float xy = 0.0f; ///< Covariance entry (0, 1) and (1, 0).
            float xz = 0.0f; ///< Covariance entry (0, 2) and (2, 0).
            float yy = 0.0f; ///< Covariance entry (1, 1).
            float yz = 0.0f; ///< Covariance entry (1, 2) and (2, 1).
            float zz = 0.0f; ///< Covariance entry (2, 2).
        };

        /**
         * \brief Immutable compact Gaussian splat snapshot for persistent GPU rendering.
         */
        class SplatCloud {
        public:
            /**
             * \brief Create a splat cloud from matching per-splat arrays.
             * \param positions Splat centers in world space.
             * \param covariances World-space covariance of each splat.
             * \param opacities Opacity of each splat.
             * \param sh Spherical harmonic and color data, with sh_floats_per_splat() floats per splat.
             * \param sh_coefficients_per_channel SH coefficients per color channel: 0, 3, 8, or 15.
             * \param antialiased True for mip/anti-aliased-trained scenes that need opacity compensation.
             * \throws std::invalid_argument If the arrays are empty, have mismatched sizes, or use an invalid SH layout.
             */
            SplatCloud(std::vector<vec3> positions,
                       std::vector<SplatCovariance> covariances,
                       std::vector<float> opacities,
                       std::vector<float> sh,
                       int sh_coefficients_per_channel,
                       bool antialiased = false);
            /// Return the splat centers in world space.
            /// \return Per-splat world-space centers.
            const std::vector<vec3> &positions() const { return positions_; }
            /// Return the world-space covariances.
            /// \return Per-splat covariances.
            const std::vector<SplatCovariance> &covariances() const { return covariances_; }
            /// Return the splat opacities.
            /// \return Per-splat opacities.
            const std::vector<float> &opacities() const { return opacities_; }
            /// Return the spherical harmonic and color data.
            /// \return Flattened SH data with sh_floats_per_splat() floats per splat.
            const std::vector<float> &sh() const { return sh_; }
            /// Return the number of SH coefficients per color channel.
            /// \return SH coefficients per channel: 0, 3, 8, or 15.
            int sh_coefficients_per_channel() const { return sh_coefficients_per_channel_; }
            /// True for mip/anti-aliased-trained scenes that need opacity compensation.
            /// \return True when opacity compensation is enabled.
            bool antialiased() const { return antialiased_; }
            /// Return the number of splats.
            /// \return Splat count.
            std::size_t size() const { return positions_.size(); }
            /// Return the number of SH floats stored per splat.
            /// \return SH floats per splat, including the three color values.
            int sh_floats_per_splat() const { return 3 + 3 * sh_coefficients_per_channel_; }

        private:
            std::vector<vec3> positions_;
            std::vector<SplatCovariance> covariances_;
            std::vector<float> opacities_;
            std::vector<float> sh_;
            int sh_coefficients_per_channel_;
            bool antialiased_ = false;
        };

        enum class PointStyle { plain, sphere, surfel };
        enum class LineStyle { plain, cylinder, cone };

        /**
         * \brief Complete backend-independent description of a draw operation.
         * \details Draw commands carry immutable geometry and explicit rendering state.
         * Backends interpret matrices using the documented Easy3D/OpenGL convention.
         */
        struct DrawCommand {
            std::shared_ptr<const Geometry> geometry; ///< Geometry snapshot to draw.
            std::shared_ptr<const SplatCloud> splats; ///< Optional persistent Gaussian splat cloud; requires overlay=true and overlay_depth_test=true, geometry must be null. Submit at most one splat command per cloud per frame; use a distinct SplatCloud snapshot for different views or models.
            std::shared_ptr<const Image> texture;     ///< Optional texture; null selects white.
            mat4 splat_view = mat4::identity();       ///< Splat camera view matrix (world to view).
            mat4 splat_projection = mat4::identity(); ///< Splat projection matrix in Easy3D/OpenGL convention.
            vec3 splat_camera_position = vec3(0);     ///< Splat eye position for SH evaluation.
            float splat_near_plane = 1e-4f;           ///< Positive splat near clip distance from projection.
            int splat_sh_degree = 3;                   ///< Active splat SH degree, clamped by the cloud coefficients.
            // Existing Easy3D/OpenGL camera convention: Y up, clip depth [-w, w].
            // Backend conversion to Vulkan is applied exactly once in the vertex shader.
            mat4 model_view_projection = mat4::identity(); ///< Model-to-clip transform in Easy3D/OpenGL convention.
            mat3 normal_matrix = mat3::identity();         ///< Inverse-transpose normal transform.
            vec4 color = vec4(1, 1, 1, 1);                 ///< Uniform RGBA multiplier.
            std::uint32_t object_id = 0;                   ///< Object ID written for picking.
            // Top-left framebuffer pixels. All zeros select the complete render target.
            // The backend uses this same rectangle for rasterization and clipping.
            ivec4 viewport = ivec4(0); ///< Top-left framebuffer viewport; zero selects the full target.
            bool lighting = false;     ///< Enable fixed directional diffuse lighting.
            // Renderer material state. Low-level commands retain basic diffuse lighting
            // unless this is enabled; drawable adapters forward the shared State here.
            bool material_lighting = false;           ///< Enable Renderer material lighting.
            // Reflects the diffuse and specular terms for the away-facing side of triangles and
            // impostor points. Without it that side keeps only the ambient term.
            bool lighting_two_sides = false;          ///< Apply material lighting to both sides.
            // Back-facing triangles, and surfel impostors whose normal faces away from the eye:
            // a proxy quad's rasterizer facing says nothing about the impostor surface.
            bool distinct_back_color = false;         ///< Use back_color for back faces.
            mat4 model = mat4::identity();            ///< Model-to-world transform.
            vec3 eye = vec3(0);                       ///< Eye position for material lighting.
            vec3 light = vec3(0, 0, 1);               ///< Directional light for material lighting.
            vec4 ambient = vec4(.05f);                ///< Ambient material color.
            vec4 specular = vec4(.4f);                ///< Specular material color.
            vec4 back_color = vec4(.8f, .4f, .4f, 1); ///< Back-face color when enabled.
            float shininess = 64;                     ///< Specular exponent.
            // Straight-alpha triangle annotations composite after the 3D scene.
            // They never write scene depth or picking IDs; depth testing is opt-in below.
            // Flat/scene-depth annotations are unlit unless lighting is enabled; the
            // lit material state below shades them like scene triangles.
            bool overlay =
                false; ///< Composite triangle annotations after the scene; overlays do not write scene depth or IDs.
            // Depth-tested alpha annotations render after the opaque scene and before
            // screen overlays. They test scene depth (<=), but never write depth or IDs.
            // Supply these in back-to-front order when they overlap; triangles only.
            // Lighting uses the material state below, and normals come from the geometry.
            bool overlay_depth_test =
                false; ///< Test triangle overlays against scene depth without writing depth or IDs; submit overlapping annotations back-to-front.
            // 3D HUD triangles share a separately cleared depth attachment, testing and
            // writing their own depth without touching scene depth or IDs. They render
            // after scene annotations and before flat HUD overlays. Mutually exclusive
            // with overlay_depth_test; requires overlay=true. Lighting is supported.
            bool overlay_independent_depth =
                false; ///< Use an independent depth buffer for 3D HUD triangles; requires overlay and excludes overlay_depth_test.
            // Flat triangle HUD samples the current frame's center-sample scene depth
            // as grayscale through its UVs. Requires overlay=true, no texture and no
            // overlay depth flags. Sampling never changes scene depth or picking IDs.
            bool scene_depth_texture =
                false; ///< Sample center-sample scene depth as grayscale through UVs; requires an untextured overlay without overlay depth flags.
            // Straight-alpha scene triangles composite over the opaque scene, tested and
            // written against the shared scene depth and IDs. They draw after opaque
            // geometry in this vector, ordered far to near by the backend. color.w is
            // the opacity. Triangle geometry only; overlays have their own blending.
            bool transparent =
                false; ///< Blend scene triangles using color.w opacity; writes scene depth and picking IDs.
            // Full-screen multiplicative shading from this frame's scene depth. Requires
            // overlay=true, no texture, no overlay depth flags. Geometry must be a quad
            // covering the viewport with the depth-texture UV convention; color carries
            // (near plane, far plane, sampling radius in pixels, strength), where the radius
            // is positive and the strength is nonnegative (one is the reference strength and
            // zero disables the shading). Background pixels keep their color because their
            // neighbor depth difference is zero, and the darkening is bounded so no depth
            // step can shade a pixel to black.
            bool eye_dome_lighting =
                false; ///< Apply eye-dome lighting from scene depth; requires a full-viewport untextured overlay quad.
            // Full-screen multiplicative ambient occlusion from this frame's scene depth.
            // Requires overlay=true, no texture, no overlay depth flags. Geometry must be
            // a quad covering the viewport with the depth-texture UV convention; color
            // carries (view-space radius, bias, unused, unused) and projection must be the
            // scene's OpenGL-convention projection matrix. Background pixels keep their
            // color, and the pass never changes scene depth or picking IDs.
            bool ambient_occlusion =
                false; ///< Apply screen-space ambient occlusion; color carries view-space radius and bias.
            // Scene triangles that are additionally rasterized into this frame's shadow
            // map before the scene. Requires triangles, a finite shadow_matrix and a
            // positive, power-of-two shadow_map_size. They render normally as well.
            bool shadow_caster = false; ///< Rasterize scene triangles into the shadow map as well as the scene.
            // Scene triangles that only receive this frame's shadow: they keep the
            // background ID (object_id must be UINT32_MAX) and are lit normally, so the
            // virtual background plane can occlude without appearing in picking.
            bool shadow_background = false; ///< Receive shadows while retaining the background picking ID.
            // Full-screen multiplicative shadow overlay. Requires overlay=true, no
            // texture, no overlay depth flags. Geometry must cover the viewport with the
            // depth-texture UV convention. Samples the frame's shadow map through the
            // shadow matrix; color carries (darkness, softness, light near, light far).
            // Softness zero compares depths directly; positive values filter blockers.
            // Never changes scene depth or picking IDs.
            bool shadow =
                false; ///< Apply a full-viewport multiplicative shadow overlay; color carries darkness, softness, light near, and light far.
            // Camera clip space -> shadow texture coordinates. Scene casters also use
            // it to map their vertices into the light view.
            mat4 shadow_matrix = mat4::identity(); ///< Camera-clip to shadow-texture transform.
            unsigned shadow_map_size = 1024;       ///< Shadow-map side length in pixels.
            // Up to two view-space halfspaces: dot(plane, vec4(view_position,1)) >= 0.
            // When clipping is active, model_view must map the geometry into view space
            // and be affine for every topology, consistently with model_view_projection.
            // Triangles/line centerlines clip geometrically; plain points test centers;
            // analytic impostors clip their actual front surface. Overlays ignore planes.
            std::vector<vec4>
                clipping_planes; ///< Up to two view-space halfspaces retaining dot(plane, [position,1]) >= 0; overlays ignore them.
            // Optional camera-free form of the planes above, already pulled back into the
            // geometry's own space by the scene host. When non-empty the geometric CPU clip
            // uses them, so moving the camera no longer changes the clip and its cache
            // survives an orbit. Left empty by low-level callers that only set view-space
            // planes, which are then pulled back through model_view as before.
            std::vector<vec4>
                object_clipping_planes; ///< Up to two halfspaces in the geometry's local space; empty means derive them from clipping_planes and model_view.
            bool discard_clipped_primitives = false; ///< Reject a primitive if any control vertex is outside.
            // Plain points use framebuffer-pixel diameters. Spheres and surfels use view-space radii,
            // after transforming their centers; model scaling does not scale the radius. Both point
            // and line sizes below are framebuffer pixels at this level: screen-space overlay
            // commands from graphics::shape already arrive that way, while drawable sizes are
            // logical and scaled by the host before submission.
            PointStyle point_style = PointStyle::plain; ///< Point rendering style.
            float point_size = 1;                       ///< Plain-point diameter in framebuffer pixels.
            // Plain points are sized in pixels and never read this field, so it stays unused for them.
            float sphere_radius = 1; ///< View-space radius for sphere/surfel impostors, independent of model scale.
            vec3 sphere_light = vec3(0.3f, 0.5f, 1); ///< View-space directional light for point impostors.
            // Surfels orient their disc by the inverse-transpose of this affine matrix's
            // linear part, using Vertex::normal (nonzero). Radius stays independent of scale.
            mat4 model_view = mat4::identity(); ///< Model-to-view transform for impostor geometry.
            mat4 projection = mat4::identity(); ///< OpenGL-convention projection for impostor geometry.
            // Line impostors transform both endpoints with model_view. Their radius is
            // in view-space units, independent of model scale. Cones taper from the
            // first endpoint (base) to the second (tip); cylinders have two flat caps.
            LineStyle line_style = LineStyle::plain; ///< Line rendering style.
            // Cylinder/cone impostors always read this radius; camera-space plain lines expand
            // by it, and screen-space plain lines never do (then it stays unused).
            float line_radius = 1; ///< View-space radius for cylinder/cone impostors, independent of model scale.
            // Plain lines use framebuffer-pixel widths. Width one retains native line
            // rasterization; other widths use butt-capped triangle ribbons, without joins.
            float line_width = 1; ///< Plain-line width in framebuffer pixels.
            // A plain line is expanded either in camera space (a world-space half-width, so its
            // width on screen changes with the distance to the camera) or in screen space (a
            // constant framebuffer-pixel width). Screen space is the default; the scene adapter
            // follows setting::lines_drawable_screen_space_width.
            bool line_screen_space_width = true; ///< Expand plain lines in screen space.
            // Coplanar line drawables move toward the camera by a small depth-relative
            // gap, so their edges stay visible over coplanar filled triangles without
            // changing surface depth. Ignored for other topologies and overlays.
            bool depth_bias = false; ///< Move coplanar lines slightly toward the camera over filled triangles.
            /// Set the window-space depth interval mapped to [0, 1].
            /// \param range (near, far) window-space depth endpoints, normally in [0, 1].
            /// Invalid values are retained for backend validation at render time.
            /// \details Endpoints use 15-bit normalized precision to preserve the 2.8 layout.
            void set_depth_range(const vec2 &range);
            /// Return the window-space depth interval mapped to [0, 1].
            /// \return (near, far) window-space depth endpoints; a component is NaN when its
            ///         stored endpoint is invalid.
            vec2 depth_range() const;

            // Packed into the 2.8 tail padding; 0x8000 marks an invalid endpoint.
            // Public storage preserves aggregate initialization and standard-layout compatibility.
            std::uint16_t depth_range_min = 0; ///< Encoded near endpoint; 0x8000 marks an invalid value.
            std::uint16_t depth_range_max = 0x7fff; ///< Encoded far endpoint; 0x8000 marks an invalid value.
        };

        // Validates and normalizes finite plane equations with nonzero normals.
        std::vector<vec4> normalize_clipping_planes(const std::vector<vec4> &planes);

        // Top-left framebuffer-pixel coordinates to the shared OpenGL clip convention.
        mat4 screen_space_projection(std::uint32_t width, std::uint32_t height);

        /**
         * \brief CPU-readable color, depth, and picking data captured from a frame.
         */
        struct FrameImage {
            /// Captured framebuffer width in pixels.
            std::uint32_t width = 0;
            /// Captured framebuffer height in pixels.
            std::uint32_t height = 0;
            /// Tightly packed RGBA8 color pixels, top row first.
            std::vector<unsigned char> rgba;
            /// Per-pixel depth in [0,1]; clear depth is 1.
            std::vector<float> depth;
            /// Object and primitive IDs associated with one pixel.
            struct Id {
                /// Object ID, or UINT32_MAX for the background.
                std::uint32_t object;
                /// Primitive ID, or UINT32_MAX when provenance is unavailable.
                std::uint32_t primitive;
            };
            // UINT32_MAX object denotes background. A UINT32_MAX primitive on a foreground
            // object denotes unavailable primitive provenance (e.g. OpenGL Viewer capture).
            /// Per-pixel picking IDs; background objects use UINT32_MAX.
            std::vector<Id> ids;
        };

        // Scene data a render() call copies back. Color-only capture skips the
        // depth and ID readbacks, which cost a full-frame copy each even when the
        // caller only needs an image (snapshots and video frames).
        /**
         * \brief Scene data read back from a rendered frame.
         */
        enum class FrameReadback {
            /// RGBA color only; depth and IDs remain empty.
            color,
            /// Color plus per-pixel scene depth and object/primitive IDs.
            color_depth_ids,
            /// No pixels are copied back; rgba, depth, and ids remain empty.
            none
        };

        /// Common diagnostics and physical-device selection parameters.
        struct RenderDeviceOptions {
            /// Enable backend validation diagnostics when supported.
            bool validation = false;
            /// Enable synchronization validation; implies validation.
            bool sync_validation = false;
            /// Enable backend profiling output when supported.
            bool profiling = false;
            /// Required physical-device name substring; empty accepts any compatible device.
            /// Vulkan then keeps the first device with the best score, so on a machine with an
            /// "RTX 3090" and an "RTX 2080 Ti" the two discrete cards tie and the one the driver
            /// lists first is used (here the "RTX 2080 Ti"). The OpenGL backend has no
            /// physical-device selection and rejects a non-empty value: the platform assigns the
            /// adapter to its context, which on that same machine was the "RTX 3090". See
            /// easy3d::DeviceOptions in viewer.h for choosing a GPU per backend.
            std::string device_name;
            /// Prefer native large points when supported; false forces portable expansion.
            bool use_native_large_points = true;
        };

        /// Color/depth/ID result for one scene pixel.
        struct ScenePixel {
            /// Object and primitive IDs; background uses UINT32_MAX.
            FrameImage::Id id{UINT32_MAX, UINT32_MAX};
            /// Scene depth in [0,1], defaulting to the clear value.
            float depth = 1.0f;
        };

        /// Picking IDs and optional depth read from a top-left framebuffer rectangle.
        struct SceneSample {
            /// Sampled region width in pixels.
            std::uint32_t width = 0;
            /// Sampled region height in pixels.
            std::uint32_t height = 0;
            /// Row-major object/primitive IDs, top row first; background uses UINT32_MAX.
            std::vector<FrameImage::Id> ids;
            /// Row-major depth in [0,1], top row first; empty when depth was not requested.
            std::vector<float> depth;
        };

        // How the frame composites commands marked DrawCommand::transparent over the
        // opaque scene. All methods leave screen overlays and picking IDs unchanged.
        enum class TransparencyMethod {
            // Straight alpha, ordered far to near per drawable and per triangle. Writes
            // scene depth and IDs, so the nearest transparent surface is pickable.
            sorted,
            // Order-independent average color accumulation, matching the depth-free
            // legacy average-color composite. Ignores opaque scene depth.
            average,
            // Order-independent front-to-back depth peeling, matching the depth-free
            // legacy effect without its min-max (front and back) pairing.
            peeling,
            // Order-independent per-pixel linked lists (Yang et al., NVIDIA 2010).
            // Stores all fragments per pixel in GPU buffers, sorts by depth, and blends.
            // Provides perfect transparency quality regardless of surface intersections.
            // Requires more memory and is slower than peeling, but produces correct results.
            linked_lists
        };

        /// Common frame-rendering parameters.
        struct RenderOptions {
            /// RGBA clear color.
            vec4 background = vec4(1);
            /// Requested MSAA sample count; one disables MSAA.
            unsigned samples = 1;
            /// Composite method for transparent commands.
            TransparencyMethod transparency = TransparencyMethod::sorted;
            /// Depth-peeling layer limit; zero requests the backend's maximum.
            unsigned peel_layers = 4;
            /// Scene data copied back from the rendered frame.
            FrameReadback readback = FrameReadback::color_depth_ids;
        };

        /// Optional effects and implementation choices reported by a device.
        struct DeviceCapabilities {
            /// Persistent GPU Gaussian splat rendering is available.
            bool splat = false;
            /// Shadow mapping is available.
            bool shadow = false;
            /// Screen-space ambient occlusion is available.
            bool ambient_occlusion = false;
            /// Eye-dome lighting is available.
            bool eye_dome_lighting = false;
            /// Supported transparency methods.
            std::vector<TransparencyMethod> transparency_methods;
            /// Native large-point rasterization is enabled.
            bool native_large_points = false;
        };

        // GPU through-selection of projected point centers in a top-left framebuffer
        // polygon. Polygon crossings use the even-odd rule (boundary included). It is
        // independent of rasterization/occlusion, point style, MSAA and scene readback.
        // PointData source IDs address bits; empty words start from zero, otherwise supply
        // ceil(source_count/32) words. Unmatched/padding bits are preserved. Nonfinite
        // points are skipped (usable for deleted vertex slots). Camera MVP uses [-w,w]
        // depth; centers outside its frustum or local halfspaces are skipped.
        /**
         * \brief Inputs for selection of point centers inside a screen polygon.
         * \details The polygon uses the even-odd crossing rule with its boundary
         * included. Selection is independent of rasterization, occlusion, point style,
         * MSAA, and scene readback. Nonfinite point positions are skipped. Vulkan
         * evaluates the selection on the GPU; the OpenGL adapter currently projects
         * and tests the CPU-backed point snapshot.
         */
        struct PointSelectionRequest {
            /// Immutable point positions and source-slot mapping.
            std::shared_ptr<const PointData> points;
            /// Polygon in top-left framebuffer pixel coordinates.
            std::vector<vec2> polygon;
            /// Selection bitset, one bit per source slot.
            std::vector<std::uint32_t> words;
            /// Transform from point-local coordinates to OpenGL clip coordinates.
            mat4 model_view_projection = mat4::identity();
            /// Framebuffer width in pixels.
            std::uint32_t width = 0;
            /// Framebuffer height in pixels.
            std::uint32_t height = 0;
            /// Clear bits inside the polygon instead of setting them.
            bool deselect = false;
            /// Up to two local-space halfspaces that points must satisfy.
            std::vector<vec4> local_clipping_planes;
        };

        /**
         * \brief Backend-independent rendering, capture, and selection interface.
         * \details Operations that synchronously access a device require external
         * synchronization per instance. Separate instances are independent.
         */
        class RenderDevice {
        public:
            /// Destroy the backend device.
            virtual ~RenderDevice() = default;
            /// Return the rendering implementation selected at build time.
            /// \return The active backend.
            virtual Backend backend() const = 0;
            /// Return a human-readable backend/device name.
            /// \return Backend/device name.
            virtual const std::string &name() const = 0;
            /// Return optional effects and implementation choices supported by this device.
            /// \return Declared device capabilities.
            virtual DeviceCapabilities capabilities() const = 0;
            /// Return the driver implementation and release, e.g. "MoltenVK 1.4.2".
            /// \return Driver name and version, empty when the driver reports neither.
            virtual const std::string &driver_version() const = 0;
            // Bit mask using the numeric sample counts (1, 2, 4, ...). Color MSAA uses
            // supported RGBA8/D32 counts; integer IDs/depth picking stay single-sampled.
            // The mask always contains 1, which is this API's "no MSAA" count: Vulkan has
            // no zero sample count, so VK_SAMPLE_COUNT_1_BIT is what disables multisampling
            // and a count of 2 or more selects the multisampled color pass.
            // No backend pipeline shades per sample, so the counts do not vary by style: an
            // analytic impostor silhouette takes part in MSAA only through the coverage of the
            // pixels it rasterizes, and a discard that is evaluated per pixel is all-or-nothing.
            /**
             * \brief Query supported MSAA sample counts as a bit mask.
             * \return Bit mask containing supported numeric sample counts (always includes 1).
             */
            virtual std::uint32_t supported_sample_counts() const = 0;
            // Synchronous offscreen capture. No window, GL context, surface or swapchain.
            // Instances are externally synchronized; separate instances are independent.
            // peel_layers bounds the front-to-back layers of TransparencyMethod::peeling;
            // zero asks for all layers, capped by the backend.
            /**
             * \brief Render commands into an offscreen framebuffer and read back results.
             * \param width Target width in pixels.
             * \param height Target height in pixels.
             * \param commands Draw commands for this frame.
             * \param options Frame settings, clear color, transparency, and readback mask.
             * \return Color, depth, and picking buffers for the rendered frame, as
             *         requested by \p options.readback.
             */
            virtual FrameImage render(std::uint32_t width,
                                      std::uint32_t height,
                                      const std::vector<DrawCommand> &commands,
                                      const RenderOptions &options = {}) = 0;
            /**
             * \brief Sample scene picking IDs and optional depth over a top-left rectangle.
             * \param width Full render-target width in pixels.
             * \param height Full render-target height in pixels.
             * \param commands Draw commands for the frame.
             * \param x Left pixel column of the requested region.
             * \param y Top pixel row of the requested region.
             * \param region_width Region width in pixels; at least one.
             * \param region_height Region height in pixels; at least one.
             * \param include_depth True to also read back scene depth in [0,1].
             * \return Sampled IDs and optional depth, top row first.
             * \throw std::out_of_range if the region is empty or exceeds the render target.
             */
            virtual SceneSample sample_region(std::uint32_t width,
                                              std::uint32_t height,
                                              const std::vector<DrawCommand> &commands,
                                              std::uint32_t x,
                                              std::uint32_t y,
                                              std::uint32_t region_width,
                                              std::uint32_t region_height,
                                              bool include_depth = false) = 0;
            // Render scene IDs and depth at one top-left framebuffer pixel center.
            // The full viewport and draw order are preserved. Overlays are excluded.
            /**
             * \brief Sample scene depth and IDs at a top-left framebuffer pixel.
             * \param width Full render-target width in pixels.
             * \param height Full render-target height in pixels.
             * \param commands Draw commands for the frame.
             * \param x Pixel column.
             * \param y Pixel row from the top.
             * \return Scene ID and depth at the pixel center.
             */
            ScenePixel sample_pixel(std::uint32_t width,
                                    std::uint32_t height,
                                    const std::vector<DrawCommand> &commands,
                                    std::uint32_t x,
                                    std::uint32_t y);
            // Render scene IDs over a top-left framebuffer rectangle. The frame is
            // rasterized once; only the requested rows are copied back.
            /**
             * \brief Sample scene picking IDs over a top-left framebuffer rectangle.
             * \details The full viewport and draw order are preserved, as in sample_pixel().
             *      The returned IDs carry the same object/primitive words the single-pixel
             *      query reports, so callers can map a primitive back through its drawable.
             * \param width Full render-target width in pixels.
             * \param height Full render-target height in pixels.
             * \param commands Draw commands for the frame.
             * \param x Left pixel column of the requested region.
             * \param y Top pixel row of the requested region.
             * \param region_width Region width in pixels; at least one.
             * \param region_height Region height in pixels; at least one.
             * \return Row-major IDs, top row first; background pixels use UINT32_MAX for both.
             * \throw std::out_of_range if the region is empty or exceeds the render target.
             */
            std::vector<FrameImage::Id> sample_ids(std::uint32_t width,
                                                   std::uint32_t height,
                                                   const std::vector<DrawCommand> &commands,
                                                   std::uint32_t x,
                                                   std::uint32_t y,
                                                   std::uint32_t region_width,
                                                   std::uint32_t region_height);
            /// Return the number of validation errors reported by the backend.
            /// \return Cumulative backend validation-error count.
            virtual unsigned validation_errors() const = 0;
            // Synchronous GPU polygon upload, compute dispatch and selection readback.
            // Externally synchronized like render(); no render targets are modified.
            /**
             * \brief Select point source slots inside a framebuffer polygon.
             * \details The shared selection contract is backend-independent. The
             *      OpenGL adapter currently evaluates it on the CPU; Vulkan uses a
             *      compute shader. Both return the same updated bitset.
             * \param request Point data, polygon, bitset, and transform for selection.
             * \return Updated selection bitset.
             */
            virtual std::vector<std::uint32_t> select_points(const PointSelectionRequest &request) = 0;
            // Cumulative position-resource realizations, useful for transfer diagnostics.
            // Rendering and selection share these uploads; attribute uploads are separate.
            /// Return cumulative point-position resource realizations.
            /// \return Cumulative number of point-position resource realizations.
            virtual std::uint64_t point_upload_count() const = 0;
            /// Return geometry/splat upload time in milliseconds for the most recent render.
            /// \details Measures new geometry or splat resource realization in that frame:
            /// CPU packing, staging writes, and GPU buffer upload/wait. Cached
            /// resources contribute zero. This is diagnostic timing for
            /// benchmarks; it does not change rendering behavior.
            /// \return Milliseconds spent realizing new geometry resources in the last frame.
            virtual double last_upload_ms() const { return 0.0; }
            /// Return transparent fragments dropped by linked-list OIT pool overflow in
            /// the most recent frame. Zero unless that frame used
            /// TransparencyMethod::linked_lists and exhausted its node pool; raise the
            /// per-pixel fragment capacity (peel_layers) to reduce dropping.
            /// Vulkan and offscreen render() calls report the frame just rendered. A
            /// presenting OpenGL frame reads the counter asynchronously (no CPU stall), so
            /// it may report the latest frame whose GPU work has completed.
            /// \return Number of fragments dropped by linked-list OIT overflow last frame.
            virtual std::uint32_t oit_dropped_fragments() const = 0;
        };

        /// Create the build-selected headless backend; unsupported requested options throw.
        std::unique_ptr<RenderDevice> create_device(const RenderDeviceOptions &options = {});

    } // namespace graphics
} // namespace easy3d
#endif

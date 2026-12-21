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


#ifndef EASY3D_MAPPLE_VIEWER_H
#define EASY3D_MAPPLE_VIEWER_H

#include <atomic>
#include <chrono>
#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <easy3d/core/types.h>
#include <easy3d/fileio/translator.h>
#include "camera_path/camera_path.h"
#include <easy3d/renderer/frame.h>
#include "camera_path/keyframe_editor.h"
#include <easy3d/renderer/state.h>
#include <easy3d/util/logging.h>
#include <easy3d/util/progress.h>
#include <easy3d/viewer/viewer.h>

#include "camera_path/generated_path.h"
#include "settings.h"

class KeyframeTimeline;
class ImGuiLayer;
namespace easy3d {
    class Drawable;
    class KeyframeInterpolator;
    class LinesDrawable;
    class Model;
    class PointCloudPicker;
    class SurfaceMesh;
    class TrianglesDrawable;
    class SurfaceMeshPicker;
    class Texture;
    class VideoEncoder;
    namespace graphics { struct DrawCommand; class TextLayoutEngine; }
}


/**
 * \brief Tests if a screen position is on a monitor that is connected.
 * \details A window position saved on a monitor that is no longer connected must not move the
 *      window out of reach, so a saved position is applied only when this is true. The launch
 *      position and File > View state both use this test.
 * \param x Horizontal screen coordinate of the window's upper-left corner.
 * \param y Vertical screen coordinate of the window's upper-left corner.
 * \return True if (x, y) is inside the work area of a connected monitor.
 */
bool on_a_monitor(int x, int y);


/**
 * \brief The Mapple shell: a Viewer with a menu bar, toolbar, docked-style panels and a log sink.
 * \details The class owns the ImGui context (through ImGuiLayer), routes window input through
 *      ImGui first, lays out the panels around the central 3D scene, and collects Easy3D log
 *      messages into the Log panel.
 */
class MappleViewer : public easy3d::Viewer, public easy3d::logging::Logger, public easy3d::ProgressClient {
public:
    /**
     * \brief Create the Mapple shell around a Viewer.
     * \param title Window title.
     * \param window Initial size, multisample count and window flags. The window is created hidden,
     *      given the saved size and place of the previous run, and shown with its first complete
     *      frame unless `visible` is false.
     * \param options DeviceOptions for the configured Easy3D backend.
     */
    explicit MappleViewer(
            const std::string &title = "Mapple",
            const easy3d::WindowOptions &window = {},
            const easy3d::DeviceOptions &options = {}
    );

    ~MappleViewer() override;

    /// Asks "Close Mapple?" when Escape or Alt + F4 closes the window. File > Quit and the
    /// window's close button close the session at once.
    bool confirm_close() override;

    /// Receives every Easy3D log message; shown in the Log panel.
    void send(easy3d::logging::Level level, const std::string &msg) override;

    /// Receives progress from a background command; called on the worker thread, so
    /// it only stores the percentage for the status bar.
    void notify(std::size_t percent, bool update_viewer) override;

    /// Adds the model and attaches a manipulator, so the Edit commands can move and
    /// rotate it and the drawables apply the resulting transform.
    easy3d::Model *add_model(std::shared_ptr<easy3d::Model> model, bool create_drawables = true,
                             bool fit_scene = true) override;

    /// Loads a model file and attaches it the same way. OBJ files are parsed together with
    /// their MTL materials, so they get one textured drawable per material part instead of
    /// a single plain one; every other format and every caller that creates its own
    /// drawables keep the default loading path.
    easy3d::Model *add_model(const std::string &file_name, bool create_drawables = true,
                             bool fit_scene = true) override;

    /// The triangles drawables that show a model's faces: the standard "faces" drawable,
    /// or the OBJ material parts that replace it. Several drawables are all the model's
    /// faces, so picking, selection and the commands that color faces reach every one.
    static std::vector<easy3d::TrianglesDrawable *> face_drawables(easy3d::Model *model);

protected:
    void init() override;

    void pre_draw() override;

    void post_resize(int w, int h) override;

    // Input hooks: return true while ImGui owns the input, so the gesture does not
    // also navigate the 3D scene.
    bool mouse_press_event(int x, int y, int button, int modifiers) override;

    bool mouse_release_event(int x, int y, int button, int modifiers) override;

    bool mouse_drag_event(int x, int y, int dx, int dy, int button, int modifiers) override;

    bool mouse_free_move_event(int x, int y, int dx, int dy, int modifiers) override;

    bool mouse_scroll_event(int x, int y, int dx, int dy) override;

    bool key_press_event(int key, int modifiers) override;

    bool key_release_event(int key, int modifiers) override;

    bool char_input_event(unsigned int codepoint) override;

    bool focus_event(bool focused) override;

private:
    struct LogLine {
        easy3d::logging::Level level;
        std::string text;
    };

    // How a pointer press selects primitives: click, rubber band, or lasso.
    enum class SelectMode { OFF, CLICK, RECT, LASSO };

    // What a finished selection gesture does with the primitives it touches.
    enum class SelectAction { REPLACE, ADD, REMOVE };

    // Selection commands that touch drawable buffers; queued from the keyboard.
    enum class SelectCommand { NONE, SELECT_ALL, CLEAR_SELECTION, INVERT_SELECTION, DELETE_SELECTION };

    // The processing command whose parameter window is open. Each command edits the
    // active model in place and reports through the Log panel.
    enum class ProcessOp {
        NONE,
        PC_ESTIMATE_NORMALS, PC_REORIENT_NORMALS, PC_NORMALIZE_NORMALS, PC_SIMPLIFY,
        PC_POISSON, PC_RANSAC, PC_DELAUNAY_2D, PC_DELAUNAY_3D,
        MESH_SMOOTH, MESH_SIMPLIFY, MESH_REMESH, MESH_FILL_HOLES, MESH_POLYGONIZE,
        MESH_FAIRING, MESH_SAMPLE,
        MESH_COMPONENTS, MESH_PLANAR_PARTITION, MESH_TRIANGULATE, MESH_DUAL,
        MESH_SUBDIVIDE_CC, MESH_SUBDIVIDE_LOOP, MESH_SUBDIVIDE_SQRT3,
        MESH_PARAMETERIZE, MESH_GEODESIC,
        MESH_REPAIR_SOUP, MESH_ORIENT_STITCH_SOUP, MESH_STITCH_REORIENT, MESH_STITCH,
        MESH_ORIENT_OUTWARD, MESH_REVERSE_ORIENTATION,
        MESH_REMOVE_ISOLATED, MESH_REMOVE_DUPLICATE_FACES,
        MESH_DETECT_SELF_INTERSECTIONS, MESH_REMESH_SELF_INTERSECTIONS,
        MESH_CLIP, MESH_SPLIT, MESH_SLICE,
        MESH_TETRAHEDRALIZE, MESH_CREATE_FROM_TEXT,
        POLY_EXTRACT_BOUNDARY,
        EDIT_GAUSSIAN_NOISE,
        PROP_HEIGHT_FIELD, PROP_CURVATURES, PROP_AMBIENT_OCCLUSION, PROP_TOPOLOGY
    };

    // Parameters of the open processing window. Model-dependent values are refreshed
    // when the window opens.
    struct SnapshotParams {
        float scale = 1.0f;         // image size = framebuffer size * scale
        int samples = 4;
        int background = 0;         // 0: current color, 1: white, 2: transparent
        bool expand = true;         // expand the frustum to the output aspect ratio
    };

    struct ProcessParams {
        int normals_k = 16;
        bool compute_curvature = false;
        int point_target = 0;
        // Distance-threshold simplification: uniform (minimum point spacing) or grid
        // (one representative per cell). Querying the average spacing fills the
        // read-only display so the threshold can be chosen relative to it.
        bool point_simplify_by_distance = false;
        bool point_simplify_uniform = true;
        float point_simplify_distance = 0.01f;
        float point_average_spacing = -1.0f;

        int poisson_depth = 8;
        float poisson_samples = 1.0f;
        bool poisson_trim = false;
        float poisson_trim_value = 6.0f;
        float poisson_island_ratio = 0.001f;

        bool ransac_plane = true;
        bool ransac_sphere = false;
        bool ransac_cylinder = false;
        bool ransac_cone = false;
        bool ransac_torus = false;
        int ransac_min_support = 1000;
        float ransac_distance = 0.005f;
        float ransac_bitmap = 0.02f;
        float ransac_normal = 0.8f;
        float ransac_overlook = 0.001f;
        bool ransac_selected_only = false;

        bool smooth_implicit = false;
        bool smooth_uniform = false;
        int smooth_iterations = 5;
        int simplify_target = 0;
        int remesh_scheme = 0;          // 0: uniform, 1: adaptive
        bool remesh_use_features = true;
        int remesh_dihedral = 60;
        float remesh_edge_factor = 1.0f;
        int hole_max_size = 50;
        float polygonize_angle = 1.0f;
        int fairing_criterion = 0;      // 0: area, 1: curvature, 2: curvature variation
        int sample_points = 1000000;
        int param_method = 0;           // 0: LSCM, 1: discrete harmonic
        bool param_uniform_weights = false;
        bool param_preview = true;

        int curvature_smoothing = 1;    // post-smoothing iterations of the curvature values
        bool curvature_two_ring = true;

        float noise_sigma = 0.001f;     // standard deviation; the Qt dialog's default

        char text_buffer[128] = "Easy3D"; // TextMesher input
        std::string font_file;          // full path to the .ttf; set when the window opens
        int text_font_size = 45;
        int text_extrusion = 10;
        int text_bezier_steps = 4;
        bool text_collision_free = true;

        float ao_radius_ratio = 0.1f;   // search radius as a fraction of the bounding-sphere radius
        int ao_samples = 128;           // cosine-weighted hemisphere rays per vertex
        float ao_bias_ratio = 0.001f;   // ray origin offset, as a fraction of the search radius
    };

    // How a drawable's scalar field is colored. The coloring itself lives in the
    // drawable's state; this keeps the Rendering panel's controls populated across
    // frames and renderer updates.
    struct ScalarFieldStyle {
        int colormap = 0;           // index into the colormap list in ui/panels.cpp
        bool discrete = false;
        int stripes = 16;
        bool clamp = true;          // ignore the value percentiles below when false
        float clamp_lower = 0.05f;
        float clamp_upper = 0.05f;
    };

    // A highlight range configured in the Rendering panel. The indices are faces of a
    // surface mesh's face drawable, or rendered primitives (points or lines) otherwise.
    struct HighlightRange {
        bool enabled = false;
        int first = 0;
        int last = 0;
    };

    // How a textured drawable samples its image: the file chosen in the Rendering
    // panel and, optionally, a stripe count that quantizes the image into bands.
    struct TextureStyle {
        std::string file;      // seeded from the drawable's texture when that is a file
        bool discrete = false;
        int stripes = 16;
    };

    // Framebuffer-to-window ratio; may differ from dpi_scaling().
    float pixel_ratio() const;

    void draw_gui();

    // ---- rendering effects (ui/panels.cpp) ----

    // The effects are declarative RenderSettings flags, so only one runs at a time:
    // enabling one turns the others off (the Qt app's Global Setting panel enforced
    // the same rules between shadow, transparency, AO and EDL).
    void set_ao_enabled(bool enabled);

    void set_edl_enabled(bool enabled);

    void set_shadow_enabled(bool enabled);

    void set_transparency_enabled(bool enabled);

    // Transparency method: 0 average color blending, 1 depth peeling, 2 per-pixel
    // linked lists. Records the choice in setting::effect_transparency_method.
    void set_transparency_method(int method);
    int transparency_method() const;
    // Whether \p method is advertised by the active rendering device.
    bool transparency_method_supported(int method) const;

    bool ao_enabled() const;

    bool edl_enabled() const;

    bool shadow_enabled() const;

    bool transparency_enabled() const;

    // Pushes the effect parameters in easy3d::setting into RenderSettings and redraws.
    void apply_effect_parameters();

    // ui/menu.cpp
    void draw_menu_bar();

    // One popup-menu row: the named icon in the icon column, the label, and the shortcut
    // right-aligned. MenuItem() cannot show an image, so the row is drawn over a hidden
    // Selectable (which still owns hover, activation and popup closing). Falls back to
    // MenuItem() when the icon is unavailable.
    bool icon_menu_item(const char *icon_name, const char *label, const char *shortcut = nullptr,
                        bool enabled = true);

    // ui/menu.cpp
    void draw_menu_edit();

    // Subtracts the first model's bounding-box center from every model, then fits the
    // scene. Models are stored in local coordinates, so this recenters the whole scene
    // without touching the camera's existing pose.
    void translational_recenter();

    // Bakes each model's manipulator transform into its points (and normals) and
    // resets the manipulator.
    void apply_manipulated_transformation();

    // Resets the current model's manipulator, discarding the live transform.
    void discard_manipulated_transformation();

    // ui/menu.cpp
    void draw_menu_select();

    // ui/menu.cpp
    void draw_menu_process();

    // ui/menu.cpp
    void draw_menu_property();

    // ui/process.cpp

    void open_process(ProcessOp op);

    // Draws the parameter window of the open processing command; input callbacks keep
    // the scene navigation away from it while it is open.
    void draw_process_dialog();

    void apply_process();

    // Runs a command that needs no parameters directly (no parameter window).
    void run_process(ProcessOp op);

    // A pending change to drawable coloring and to the Rendering panel's selection.
    // The worker-thread algorithm fills only the description; finalize_process() attaches
    // the target model and hands it to update_ui(), which applies it on the UI thread.
    struct ShowRequest {
        bool active = false;
        bool clear_selection = false;
        easy3d::State::Method method = easy3d::State::UNIFORM_COLOR;
        easy3d::State::Location location = easy3d::State::FACE;
        std::string name;
        easy3d::Model *model = nullptr; // set when queued or applied
    };

    // Commands heavy enough to run on a worker thread. The algorithm mutates the
    // model off the main thread; everything that touches drawables, renderers or the
    // graphics context happens in finalize_process() after the thread joins.
    struct ProcessJob {
        std::thread thread;
        std::atomic<bool> done{false};
        std::atomic<int> percent{-1};   // -1 until the algorithm reports progress
        bool cancelable = false;        // the algorithm polls ProgressLogger::is_canceled()
        bool cancel_requested = false;
        bool failed = false;            // the algorithm threw; it was logged in the thread
        easy3d::Model *target = nullptr;                  // the model the command edits
        std::shared_ptr<easy3d::Model> result;            // new model handed to the viewer on finalize
        ShowRequest show;                                  // presentation request for update_ui()
        std::chrono::steady_clock::time_point start;
    };

    static bool is_long_running(ProcessOp op);

    // The former body of apply_process(): runs the command. A command that runs on a
    // worker thread must not touch GPU resources or UI state; it puts a new model in
    // \p new_model and a presentation request in \p show for the UI thread to apply.
    void run_process_algorithm(easy3d::Model *model, ShowRequest &show,
                               std::shared_ptr<easy3d::Model> &new_model);

    void start_process_job();

    // Joins a finished job and adopts its result model on the main thread.
    void poll_process_job();

    void finalize_process(easy3d::Model *model, std::chrono::steady_clock::time_point start,
                          const ShowRequest &show);

    void request_process_cancel();

    // ui/properties.cpp

    // Opens the floating Properties window on the active model.
    void open_properties_window();

    // Floating, non-modal property editor: lists the model's vertex, face, edge and
    // halfedge properties; right-clicking one removes, renames, converts or colors
    // by it. The scene stays interactive while it is open.
    void draw_properties_window();

    // Points, lines and triangles drawables (and the appearance saved by the
    // selection display) that colored by old_name now color by new_name; an empty
    // new_name resets them to uniform coloring. Keeps the view valid instead of
    // leaving stale property references.
    void sync_property_references(easy3d::Model *model, easy3d::State::Location location,
                                  const std::string &old_name, const std::string &new_name);

    // Colors the drawable that draws the given location by the color property and makes
    // it the drawable the Rendering panel edits, so the property is visible immediately.
    // While a selection is shown, the colors become the appearance restored when the
    // selection ends.
    void apply_color_property(easy3d::Model *model, easy3d::State::Location location,
                              const std::string &name);

    // ui/snapshot.cpp
    void open_snapshot_dialog();

    void draw_snapshot_dialog();

    // ui/animation.cpp

    // Floating, non-modal window: keyframe count and navigation, playback, and the
    // keyframe interpolation settings. The scene stays interactive so the user can
    // move the camera and add keyframes while it is open.
    void open_animation_window();

    void draw_animation_window();

    // The path modes' shared parameter: the rule that decides the path's one up direction,
    // and the direction it resolves to right now. Walk and flight stand their poses on it;
    // Orbit runs its rotation axis along it.
    bool draw_ground_up_rule();
    // The Walk and Flight modes' second shared parameter: whether a track climbs with the
    // ground under it or keeps one altitude. Orbit has no ground track, so it skips this one.
    bool draw_follow_slopes_rule();
    // The Walk and Flight modes' shared parameter: the keyframe spacing along the track,
    // in scene heights (one value for both tracks).
    bool draw_keyframe_spacing();

    // Whether the Camera Path window is in editing mode: opened, and not closed since.
    // Inside it Alt is the keyframe handles' modifier and never touches the model.
    bool camera_path_editing_mode() const { return show_animation_window_; }

    void add_camera_keyframe();

    void remove_last_camera_keyframe();

    void clear_camera_path();

    void toggle_camera_path_playback();

    // Steps the keyframe interpolation one sample when its period has elapsed; called
    // from pre_draw() while playback runs, since the base Viewer no longer owns one.
    void advance_camera_path();

    // Stops playback and moves the camera to a keyframe.
    void goto_camera_keyframe(int index);

    // Shows/hides the camera path and keyframe cameras, widening the scene radius
    // while visible so the whole path stays in the depth range.
    void set_camera_path_visible(bool visible);

    void import_camera_path();

    void export_camera_path();

    // The one-shot tool the app has armed; Off means no tool owns the next gesture.
    enum class PathTool {
        Off,         // no path tool is armed
        GroundWalk,  // the next drag on the ground becomes a walking route
        Orbit,       // the next click picks the orbit axis
        Flight,      // the next drag traces the camera track
        Aim          // the next click or stroke re-aims the last generated path
    };

    // One-shot path tools. Arming makes the next gesture in the scene belong to the
    // tool and the tool disarms itself once its gesture is applied: a drag traces a
    // walking route along the ground, a click or drag sets the orbit axis, a drag
    // traces a flight track, and a click or drag re-aims the path the last of those
    // generated. Esc or the window's Cancel button disarms a tool immediately.
    void arm_camera_path_tool(PathTool tool);
    void cancel_camera_path_tool();
    void cancel_path_gesture();

    // Turns the traced stroke into walking keyframes appended to the path. The
    // stroke is split into segments where a drag sample missed the visible surface.
    void commit_ground_route();

    // Turns the traced stroke into flight keyframes appended to the path: the stations
    // rise along the path's up direction above each foot and, with nothing aimed at,
    // look at the ground the track runs towards rather than straight down.
    void commit_flight_track();

    // Applies the orbit gesture: the axis rises from the surface under the clicked
    // screen point \p anchor in the direction of the path's up rule. The orbit replaces
    // the path (Ctrl+Z restores it).
    void apply_orbit_gesture(const easy3d::vec2 &anchor);

    // ---- Camera path editing ------------------------------------------------
    // Every edit produces one keyframe list from the path as it was and writes it whole
    // (write_camera_path). There are exactly three, and rebuild_generated_paths() picks one:
    //
    //   rebuild_blocks()         a setting a block reads changed: every block is sampled again from
    //                            its source, so its range becomes the poses the source gives.
    //   translate_path_height()  only the eye or flight height changed: every keyframe of the path
    //                            moves by one vector, nothing is sampled, nothing stays put.
    //   respace_path()           only the keyframe spacing changed: the curve the interpolator plays
    //                            is sampled again at the spacing, between its first and last pose.
    //
    // A block records only what a path is generated from - its source, the settings it was built
    // with, the scene it was built for - and the range of keyframes it covers. No keyframe records
    // where it came from, so a generated, inserted or moved pose is one kind of thing.
    using GeneratedPath = mapple::GeneratedPath;

    const GeneratedPath *latest_generated_path() const;
    // The recorded mode whose parameters remain editable after its one-shot tool disarms.
    PathTool path_parameters_tool() const;
    PathTool generated_path_tool() const;
    const char *generated_path_aims() const;
    void clear_generated_paths();

    // The keyframe list gained (delta +1) or lost (-1) an entry at index: each block keeps its
    // range over the keyframes it covers. Nothing records where that keyframe came from.
    void generated_path_keyframes_changed(int index, int delta);

    bool load_camera_path(const std::string &file_name);
    bool save_camera_path(const std::string &file_name) const;

    // The one entry point of an edit: brings the generated blocks up to date with the current
    // settings by picking the edit the change calls for (every block when force is set). Returns
    // false only when the path cannot be written or its blocks no longer fit it. Parameter drags
    // share one undo point: the first rebuild snapshots and later ones in the same interaction do
    // not, and a gesture that already snapshotted when its tool was armed passes record_undo false.
    bool rebuild_generated_paths(bool force = false, bool record_undo = true);

    // The three edits. Each reports false when the change is not one it handles, so
    // rebuild_generated_paths() moves on to the next; none of them snapshots undo itself.
    bool rebuild_blocks(const mapple::CameraPath::Settings &settings);
    bool translate_path_height(const mapple::CameraPath::Settings &settings);
    bool respace_path(const mapple::CameraPath::Settings &settings);
    // Whether every block's range still fits the path as it is.
    bool block_ranges_valid() const;
    // The bookkeeping every edit ends with: the selection follows the pose it pointed at, the
    // timeline is invalidated, the view covers the new path and the drag keeps its first undo point.
    void finish_path_edit(const std::vector<easy3d::Frame> &frames,
                          const std::vector<int> &old_to_new);

    // The Aim tool's release: one picked point aims every pose of the last path there, a traced
    // stroke one point per pose at its fraction of the length the camera drives. The poses keep
    // their places, so aiming samples nothing; the stroke is recorded on the block, so a later
    // parameter change aims the poses it generates at the same points.
    void commit_aim_stroke();

    // Registers `source` as a block at the end of the path and samples it. Returns how many
    // keyframes it added, or -1 when it builds nothing, the path then left as it was.
    int append_generated_path(mapple::CameraPath::Source source);

    // The path as it was before the last path tool was armed or keyframe edit, for
    // Ctrl+Z. One level: restoring it consumes the snapshot.
    struct CameraPathSnapshot {
        std::vector<easy3d::Frame> frames;
        std::vector<float> times;
        std::vector<float> dwells;
        // The recorded aim of each keyframe, one entry per pose: a restored path keeps the
        // points its poses were built - or aimed - to look at, not only the poses.
        std::vector<mapple::KeyframeAim> aims;
        bool periodic = false;
        std::vector<GeneratedPath> generated_paths;
        int keyframe_index = -1;
        bool valid = false;
        // True after rebuild_generated_paths() writes a path. It keeps the next parameter
        // update in the same drag from replacing that drag's undo point; every other edit
        // starts a new snapshot and clears it.
        bool from_rebuild = false;
    };
    void snapshot_camera_path();
    // Restores the snapshot taken before the last tool or edit; false without one.
    bool undo_camera_path();

    // The one writer for a whole-path replacement. Matching pose/time sizes and dwell
    // counts are checked before touching the active path; the replacement is atomic.
    // Like file loading, it accepts coincident poses and nonmonotone timestamps.
    // replace_keyframes() drops recorded targets, so each pose's aim travels beside it:
    // \p aims is either empty (a path whose aims are all derived from the poses) or one
    // entry per pose, and a recorded entry gets its point written back. Anything else is
    // refused before the path is touched.
    bool write_camera_path(const std::vector<easy3d::Frame> &frames,
                           const std::vector<float> &times,
                           const std::vector<float> &dwells,
                           const std::vector<mapple::KeyframeAim> &aims,
                           bool periodic);
    // Widens the view to cover the authored poses without ever shrinking it.
    void grow_scene_radius_over_path();

    // The Camera Path window's timeline strip. It lives as long as the window so its
    // cached segment layout survives between frames; the path it shows is invalidated
    // when a keyframe edit changes the timing (edit_camera_path_timing()).
    std::unique_ptr<KeyframeTimeline> keyframe_timeline_;
    // Applies a new dwell time to keyframe \p index: the library path, the strip's
    // layout and the path drawn in the scene all depend on it.
    void edit_camera_path_timing(std::size_t index, float dwell_seconds);
    // The path's duration (travel + dwell), read from the keyframes as the strip draws it.
    float camera_path_duration() const;

    // Keyframe editing lives in KeyframeEditor (applications/Mapple/camera_path/keyframe_editor.h):
    // the selected keyframe, its gizmo (sized to the camera glyph, see
    // camera_marker_width()), the handle and glyph drags, aiming at a clicked point,
    // and the insert/delete edits on the path. With editing on, the selected keyframe
    // shows its gizmo; a press on the glyph drags it in the view plane through its
    // position (the plane through its up with Shift), an axis arrow drags it along
    // that axis, and a ring turns its pose around that axis. Esc restores the pose.
    // The editor performs no picking: keyframe_at() supplies the glyph under the
    // cursor; the editor owns the selection the path UI acts on.
    // The keyframe whose camera glyph is under the cursor, or -1 (the editor's glyph
    // picking; the scene pick waits for the frame, as the app's other picks do).
    int keyframe_at(int x, int y) const;
    // Turns the selected keyframe so its view direction points at the scene surface
    // under (x, y), keeping the pose's own up. False when the click misses the scene.
    bool aim_selected_keyframe_at(int x, int y);

    // Inserts a keyframe after the selected one (the pose and time are interpolated,
    // see KeyframeEditor) and shows the path.
    void insert_camera_keyframe();
    // Deletes the selected keyframe.
    void delete_camera_keyframe();

    // Tells the editor whether its handles are on: in Camera Path editing mode (the
    // Camera Path window is open), Alt held (the editor also refuses to edit during
    // playback).
    void sync_keyframe_editing();
    // Alt pressed or released: in editing mode the keyframe handles follow it.
    void set_alt_held(bool held);

    // The visible surface under (x, y): the ground-contact point of a route sample.
    // False when the ray misses every visible primitive.
    bool route_point_at(int x, int y, easy3d::vec3 &point) const;

    // Width, in world units, of the keyframe camera glyphs; the drawn glyphs and their
    // rebuilt geometry use the same width.
    float camera_marker_width() const;

    // Rebuilds the path and the keyframe camera glyphs in the scene: one camera glyph
    // per keyframe, the interpolated polyline, and a purple segment from every keyframe
    // that records an aim to the point it must keep looking at. They are ordinary
    // drawables, so the scene occludes them and the pivot gesture lands on the glyphs;
    // all of them are hidden while the path plays or a video records, and removed when
    // the path is hidden.
    void update_camera_path_guides();

    // Removes the guide drawables so the scene bounds no longer include them; the
    // caller restores the bounds afterwards.
    void release_camera_path_guides();

    // Draws the walking or flight stroke being traced in the scene's overlay layer.
    void append_path_stroke_overlay(std::vector<easy3d::graphics::DrawCommand> &commands) const;

    // Video recording needs FFmpeg; without it recording_video() is always false.
#ifdef HAS_FFMPEG
    // One camera-path video. The frames are rendered through Viewer::capture() one
    // per drawn frame, so the progress window reacts and can cancel; the encoder
    // finalizes the stream when it is destroyed.
    struct VideoRecording {
        std::unique_ptr<easy3d::VideoEncoder> encoder;
        std::vector<easy3d::Frame> frames;   // interpolated path, rendered in order
        std::size_t next_frame = 0;          // index of the frame rendered next
        int width = 0, height = 0;           // encoded size (multiples of 8)
        int capture_width = 0, capture_height = 0; // view size when recording started
        // Multisample count of the recorded frames: the choice in the Camera Path
        // window, not the window's own MSAA.
        unsigned samples = 1;
        std::vector<unsigned char> pixels;   // cropped frame handed to the encoder
        std::string file_name;
        std::chrono::steady_clock::time_point start;
        easy3d::Frame camera;                // camera state restored when it ends
        bool snapshot_hud = true;
        bool cancel_requested = false;
        // Out of line: VideoEncoder is only forward declared in this header.
        ~VideoRecording();
    };
#endif

    // True while a camera-path video is being recorded.
    bool recording_video() const;

    // Opens the save dialog and starts recording the camera path (no-op without
    // FFmpeg and with fewer than two keyframes).
    void record_camera_path();

    // Renders and encodes one video frame per drawn frame; called from pre_draw()
    // so the scene is rendered outside draw_gui() and the UI stays responsive.
    void advance_video_recording();

    // Modal progress window of the running recording.
    void draw_record_progress();

    // Asks the running recording to stop; the frames written so far are kept.
    void cancel_video_recording();

    // ui/menu.cpp
    // App-owned file dialogs: Viewer's start in resources/data and know nothing
    // about recent files. These start in the last-used directory and remember
    // every successfully opened or saved file.
    bool open() override;

    bool save() const override;

    // Writes/restores the window geometry, background color, projection, camera and
    // snapshot settings to/from a .view file (JSON). A parameter missing from the
    // file keeps its value.
    void save_view_state();
    void save_view_state(const std::string& file_path);

    void restore_view_state();

    // Adds a file chosen from File > Open Recent and fits the camera to it.
    void open_recent_file(const std::string &file);

    // File > Loading option: configures the process-wide Translator consulted by the
    // file loaders, and logs the new mode.
    void set_load_translation(easy3d::Translator::Status status);

    // ui/panels.cpp
    void draw_toolbar(float x, float y, float w, float h);

    // One toolbar button: the named icon from Mapple's icons directory with `label` as its
    // tooltip, or a plain text button when the icon is unavailable.
    bool toolbar_button(const char *icon_name, const char *label);

    void draw_model_info(easy3d::Model *model);

    void draw_panels(float x, float y, float w, float h);

    void draw_rendering_panel(float x, float y, float w, float h);

    // Reconciles the Rendering panel's UI state with the current model's drawables and
    // applies any pending show/color request. Call on the UI thread. Scalar and texture
    // styles are user preferences and are left untouched.
    void update_ui();

    // Queues a coloring change and makes its drawable the one the Rendering panel edits.
    // update_ui() applies it on the UI thread.
    void request_show_coloring(easy3d::Model *model, easy3d::State::Method method,
                               easy3d::State::Location location, const std::string &name);

    void apply_pending_show();

    // Color scheme combo of one drawable (uniform color, a color property, texture
    // coordinates, or a scalar field) and, for scalar fields, the colormap controls.
    void draw_color_scheme(easy3d::Model *model, easy3d::Drawable *drawable);

    // The texture of a scalar field style, from the colormap list in ui/panels.cpp.
    easy3d::Texture *scalar_texture(const ScalarFieldStyle &style) const;

    // Texture controls of a textured drawable: the image, its optional stripes,
    // and the repeat factors.
    void draw_texture_controls(easy3d::Model *model, easy3d::Drawable *drawable);

    // Vector-field block of the editor: the vec3 fields the drawable can show,
    // and the scale of the shared "vector - <field>" lines drawable.
    void draw_vector_field_controls(easy3d::Model *model, easy3d::Drawable *drawable);

    // Shows the field's lines drawable, creating it with a buffer update function
    // on first use. The location is where the drawable samples the field.
    void show_vector_field(easy3d::Model *model, const std::string &field,
                           easy3d::State::Location location);

    // Re-applies a scalar field style to the named property. The property must be
    // passed explicitly: the drawable's own name is reset when it switches to
    // uniform coloring, so it cannot be used to return to the previous scalar field.
    // This sets the state only; the caller calls Drawable::update() when the texcoords or
    // the vertex layout change (a new field, or another clamp range).
    void apply_scalar_style(easy3d::Drawable *drawable, easy3d::State::Location location,
                            const std::string &property, const ScalarFieldStyle &style);

    void draw_models_panel(float x, float y, float w, float h);

    // Whether the row is part of the Models panel's selection.
    bool model_row_selected(const easy3d::Model *model) const;

    // Applies a click on a row: plain click selects only that row, Ctrl/Cmd toggles
    // it, Shift extends the selection from the anchor. Makes the row the active model,
    // refreshes the selection view, and fits the camera when auto focus is on.
    void click_model_row(easy3d::Model *model);

    // The rows a batch command acts on, in scene order: the selection, or the active
    // model when nothing is selected.
    std::vector<easy3d::Model *> selected_models() const;

    // Drops selected, renamed or anchored models that are no longer in the scene.
    void prune_model_selection();

    // Replaces the selection with its complement in scene order.
    void invert_model_selection();

    // Models panel commands (context menu and buttons). Each logs its result.
    void duplicate_model(easy3d::Model *model);
    void merge_selected_models();
    void decompose_selected_models();
    // One confirmation for the whole selection; the deletion itself is deferred to
    // the end of the panel so the list is never modified mid-iteration.
    void delete_selected_models();
    // Copies the active model's drawable styles (state, point/line/triangle extras and
    // the panel's scalar/texture records) onto same-named drawables of every other
    // model of the same type: a surface mesh styles surface meshes only, not point
    // clouds or polygonal meshes. Visibility and selection are part of the state and
    // travel with it; topology-dependent records stay per model.
    void apply_style_to_all_models();
    // One drawable kind of apply_style_to_all_models(): pairs by name, copies the style and
    // rebuilds the target's buffers, so the copied coloring scheme becomes visible.
    void propagate_drawable_style(easy3d::Model *source, easy3d::Model *target,
                                  const std::vector<easy3d::Drawable *> &from_drawables,
                                  const std::vector<easy3d::Drawable *> &to_drawables);
    void begin_rename_model(easy3d::Model *model);
    void commit_rename_model();
    // Selected only: the active model visible and every other model hidden; turning it
    // off shows every model again, as the Qt panel did.
    void set_models_selected_only(bool on);
    void set_models_auto_focus(bool on);

    void draw_log_panel(float x, float y, float w, float h);

    void draw_status_bar(float x, float y, float w, float h);

    void draw_about_window();

    // A 4 px drag handle between the scene and a panel. dragging along the axis
    // adjusts *value by sign * mouse_delta.
    void draw_splitter(const char *id, float x, float y, float w, float h,
                       bool resize_width, float *value, float sign,
                       float min_value, float max_value);

    // ---- selection (mapple_viewer.cpp) ----

    // The scene area left free by the menu, toolbar, status bar and panels, in
    // logical window coordinates; recorded every frame by draw_panels(). A gesture
    // or hover query only starts inside it.
    bool point_in_scene(int x, int y) const;

    void set_select_mode(SelectMode mode);

    // Runs work queued by input callbacks: they cannot touch GPU resources because
    // the graphics context is not guaranteed current during event dispatch. Called
    // first in draw_gui(), when it is.
    void process_pending_work();

    // Applies a finished click/region gesture to the current model.
    void perform_selection(int x, int y, SelectAction action);

    void cancel_selection_gesture();

    void select_region(SelectAction action);

    void select_all_primitives();

    void clear_selection();

    void invert_selection();

    void confirm_delete_selected();

    void delete_selected_primitives();

    // Number of selected faces or points of the current model (cached; see
    // invalidate_selection_count()).
    std::size_t selection_count();

    void invalidate_selection_count() { selection_count_dirty_ = true; }

    // Tints the elements marked in v:select/f:select over the drawable's own
    // coloring, and drops the tint when the selection is empty.
    void refresh_selection_display(easy3d::Model *model);

    // Rebuilds the selection drawable's buffers from the model. A topology change
    // (deleted vertices or faces) leaves the drawable with the geometry from before
    // it, while the highlight mask is sized per rendered primitive, so the mask must
    // be applied only after the buffers reflect the new model.
    void refresh_selection_after_model_change(easy3d::Model *model);

    // Refreshes the selection display after a selection change.
    void finish_selection_change(easy3d::Model *model);

    // Drops saved styles and hover references to a model that is about to be deleted.
    void forget_model(easy3d::Model *model);

    // Hover readout and the hovered face's edge outline (throttled; see update_hover()).
    void update_hover(int x, int y);

    void clear_hover();

    // ---- distance measurement (mapple_viewer.cpp) ----

    // Arms the one-shot two-click distance tool; pressing it again (or Esc) clears the
    // measurement and disarms. The first click places a marker, the second completes
    // the segment, reports the distance in the status bar and disarms the tool.
    void arm_measure();

    void measure_click(int x, int y);

    // Hides the guides, disarms the tool and drops the status-bar readout.
    void clear_measurement();

    // Appends the rubber-band/lasso hint geometry to the overlay commands; the
    // caller inserts them before the ImGui geometry so hints stay under the UI.
    void append_selection_overlay(std::vector<easy3d::graphics::DrawCommand> &commands) const;

    // Appends the hovered face's fill: a depth-tested world-space triangle overlay,
    // so the cue never touches the drawable's highlight mask.
    void append_hover_overlay(std::vector<easy3d::graphics::DrawCommand> &commands) const;

    // Appends the distance annotation: the endpoint markers and the segment between
    // them. It is a screen-space overlay because the chord between two surface points
    // runs through the model and scene geometry would be occluded.
    void append_measure_overlay(std::vector<easy3d::graphics::DrawCommand> &commands) const;

    // Appends the three world axes through the scene's center while the camera path is on
    // screen: the reference for the up direction the path modes ask the user to choose. They are
    // editing guides like the glyphs and the path, so they are left out while the path plays or a
    // video records, and come back when it stops.
    void append_scene_axes_overlay(std::vector<easy3d::graphics::DrawCommand> &commands) const;

    // Appends the manipulated-frame box of every visible model whose transform is not the
    // identity. The box only indicates a pending transformation, so Alt, the clipping
    // plane and Camera Path editing do not change its visibility.
    void append_manipulator_frame(std::vector<easy3d::graphics::DrawCommand> &commands) const;

private:
    std::unique_ptr<ImGuiLayer> imgui_;

    // Loaded in the constructor, written back in the destructor. Mutable because
    // save() is a const Viewer override that still records the saved file.
    mutable AppSettings settings_;

    float menu_height_ = 0.0f; // height of the main menu bar this frame

    bool show_rendering_panel_ = true;
    bool show_models_panel_ = true;
    bool show_log_panel_ = true;
    bool show_about_ = false;

    // Properties window: the model it edits, whether internal bookkeeping properties
    // are listed, and the pending rename (property, location, edited name).
    bool show_properties_window_ = false;
    bool focus_properties_window_ = false;
    bool show_internal_properties_ = false;
    easy3d::Model *properties_model_ = nullptr;
    bool open_rename_popup_ = false;
    std::string rename_property_;
    easy3d::State::Location rename_location_ = easy3d::State::VERTEX;
    std::string rename_error_;
    char rename_buffer_[128] = {};

    bool show_snapshot_dialog_ = false;
    SnapshotParams snapshot_params_;
    // A restored view state carries the sample count its figure was rendered with;
    // opening the dialog must not re-seed it from the window.
    bool snapshot_samples_restored_ = false;

    bool show_animation_window_ = false;
    // The camera path (keyframes, playback state and drawing) belongs to the app: the
    // base Viewer no longer owns a KeyframeInterpolator.
    std::unique_ptr<easy3d::KeyframeInterpolator> kfi_;
    bool show_camera_path_ = false;
    std::chrono::steady_clock::time_point next_camera_path_frame_;
    // The keyframe camera glyphs and the interpolated path: standalone drawables in the
    // scene. The stored poses and width are the ones the glyph buffers were built with.
    std::shared_ptr<easy3d::TrianglesDrawable> camera_markers_;
    std::shared_ptr<easy3d::LinesDrawable> camera_path_line_;
    // The purple segment from an aimed keyframe's camera to the point it must keep looking
    // at, one segment per keyframe that records a target; shown with the glyphs.
    std::shared_ptr<easy3d::LinesDrawable> camera_aim_lines_;
    std::vector<easy3d::Frame> camera_markers_frames_;
    // The aim each glyph was built with, so a changed or removed target redraws the segment.
    std::vector<mapple::KeyframeAim> camera_markers_aims_;
    float camera_markers_width_ = 0;
    std::size_t camera_markers_faces_per_glyph_ = 0; // maps a picked triangle to its keyframe
    // Whether Alt is currently held. In Camera Path editing mode (the Camera Path window is
    // open), Alt is the keyframe handle modifier and never manipulates the model; see
    // sync_keyframe_editing().
    bool alt_held_ = false;
    // Selection, handle and glyph drags, aiming, insert/delete, and the selected
    // keyframe's overlay (created in init(), once the path exists).
    std::unique_ptr<mapple::KeyframeEditor> keyframe_editor_;
    // Walking, orbit and flight keyframe creation (created in init()).
    std::unique_ptr<mapple::CameraPath> camera_path_;
    // Which one-shot path tool owns the next gesture.
    PathTool path_tool_ = PathTool::Off;

    // The gesture owned by the armed one-shot path tool. A route, track or aim stroke
    // keeps the accepted screen trail for the live preview and the picked surface
    // samples, split into segments where the drag left the visible surface.
    bool tracing_route_ = false;
    std::vector<easy3d::vec2> route_stroke_screen_;           // accepted drag trail, logical window coordinates
    // The picked surface points the camera stands on: the path's up direction is one for
    // the whole path, so a sample is only a point.
    std::vector<easy3d::vec3> route_segment_;                 // points of the current segment
    std::vector<std::vector<easy3d::vec3>> route_segments_;   // segments completed by a missed pick

    // Every generated block still represented in the current keyframe path, in path order: each
    // keeps the source and the settings it was built from and the range of keyframes it covers.
    // Importing or clearing the path discards them, because the remaining poses have no source.
    std::vector<GeneratedPath> generated_paths_;
    CameraPathSnapshot camera_path_snapshot_;

    float left_width_ = 250.0f;
    float right_width_ = 300.0f;
    float log_height_ = 170.0f;

    std::mutex log_mutex_;
    std::deque<LogLine> log_;
    std::size_t log_generation_ = 0;     // incremented on every appended line
    std::size_t last_seen_generation_ = 0; // UI-thread view, for auto-scrolling
    bool log_auto_scroll_ = true;
    static constexpr std::size_t max_log_lines_ = 2000;

    // Deferred so the Models panel never modifies the scene while iterating its list.
    std::vector<easy3d::Model *> pending_deletes_;
    std::set<easy3d::Model *> model_selection_;
    easy3d::Model *model_selection_anchor_ = nullptr; // Shift-click range start
    easy3d::Model *renaming_model_ = nullptr;         // the row that shows an edit box
    char model_rename_buffer_[256] = {};
    bool rename_focus_ = false;          // focus the edit box on the next frame
    bool models_auto_focus_ = false;     // fit the camera when the active model changes
    bool models_selected_only_ = false;  // show only the active model
    bool mouse_captured_ = false;        // ImGui owned the press; keep the whole gesture away from the scene
    bool manipulating_model_ = false;    // an Alt+drag started this gesture on the current model

    int scene_x_ = 0, scene_y_ = 0, scene_w_ = 0, scene_h_ = 0; // logical, updated every frame

    SelectMode select_mode_ = SelectMode::OFF;
    bool selecting_ = false;            // a selection gesture is in progress
    SelectAction select_action_ = SelectAction::REPLACE; // from the press modifiers
    easy3d::vec2 select_start_ = easy3d::vec2(0); // logical window coordinates
    easy3d::vec2 select_end_ = easy3d::vec2(0);
    std::vector<easy3d::vec2> lasso_; // logical window coordinates

    // Distance measurement: the armed one-shot tool and the picked points
    // (0: none, 1: first placed, 2: complete). The annotation is drawn as an overlay.
    bool measure_armed_ = false;
    bool pending_measure_pick_ = false;
    int measure_pick_x_ = 0, measure_pick_y_ = 0;
    int measure_point_count_ = 0;
    easy3d::vec3 measure_start_ = easy3d::vec3(0);
    easy3d::vec3 measure_end_ = easy3d::vec3(0);
    float measure_distance_ = 0.0f;
    // Draws the distance label at the segment midpoint; created on first use.
    mutable std::unique_ptr<easy3d::graphics::TextLayoutEngine> measure_text_engine_;
    mutable bool measure_text_font_tried_ = false;

    // Deferred work: input callbacks record requests, draw_gui() executes them.
    bool pending_mode_ = false;
    SelectMode pending_select_mode_ = SelectMode::OFF;
    bool pending_pick_ = false;
    bool pending_region_ = false;
    int pending_x_ = 0, pending_y_ = 0;
    SelectAction pending_action_ = SelectAction::REPLACE;
    SelectCommand pending_command_ = SelectCommand::NONE;
    bool pending_hover_ = false;
    int hover_x_ = 0, hover_y_ = 0;
    // The aim gesture (an Alt+click in editing mode) is picked after the release like the
    // other tools: the press only records where it landed, and a drag cancels it.
    bool aim_click_pending_ = false;
    int aim_click_x_ = 0, aim_click_y_ = 0;
    bool pending_aim_pick_ = false;
    int aim_pick_x_ = 0, aim_pick_y_ = 0;

    // Pickers borrow the camera; rendered queries are executed by the shared render device.
    std::unique_ptr<easy3d::PointCloudPicker> point_picker_;
    std::unique_ptr<easy3d::SurfaceMeshPicker> mesh_picker_;

    // Keyed by model, then drawable name: a renderer update may recreate drawables
    // while keeping their names.
    std::map<easy3d::Model *, std::map<std::string, ScalarFieldStyle>> scalar_styles_;

    // Highlight ranges set in the Rendering panel, keyed like the scalar styles.
    std::map<easy3d::Model *, std::map<std::string, HighlightRange>> highlight_ranges_;

    // Texture settings and vector-field selection, keyed like the scalar styles.
    // The vector-field scale is per field because the "vector - <field>" lines
    // drawable is shared by every drawable that shows the same field.
    std::map<easy3d::Model *, std::map<std::string, TextureStyle>> texture_styles_;
    std::map<easy3d::Model *, std::map<std::string, std::string>> vector_fields_;      // drawable -> field
    std::map<easy3d::Model *, std::map<std::string, float>> vector_field_scales_;      // field -> scale

    // The drawable whose editor the Rendering panel shows, keyed by model and stored
    // by name: a renderer update may recreate the drawables while keeping their names,
    // and each model keeps its own selection.
    std::map<easy3d::Model *, std::string> active_drawables_;
    ShowRequest pending_show_;
    const easy3d::Model *counted_model_ = nullptr;
    std::size_t selected_count_ = 0;
    bool selection_count_dirty_ = true;

    bool show_pick_readout_ = true;
    easy3d::Model *hover_model_ = nullptr;       // clears the hover when its model is deleted
    std::vector<easy3d::vec3> hover_face_;       // world-space triangles of the hovered face
    std::string hover_text_;
    std::chrono::steady_clock::time_point hover_stamp_;

    ProcessOp process_op_ = ProcessOp::NONE;
    ProcessParams process_params_;
    std::unique_ptr<ProcessJob> process_job_;

    // The recording that owns the screen and blocks scene input until it finishes
    // or is cancelled.
#ifdef HAS_FFMPEG
    std::unique_ptr<VideoRecording> video_recording_;
    int video_bitrate_mbps_ = 8;
    // Multisample count of the recorded frames, chosen in the Camera Path window and
    // kept across runs like the bitrate. Recorded frames go through capture(), not
    // through the window, so the view's own count says nothing about the video.
    int video_samples_ = 4;
#endif

    static const char *process_title(ProcessOp op);
};


#endif // EASY3D_MAPPLE_VIEWER_H

/** \cond LICENSE
 * Copyright (C) 2015 Liangliang Nan <liangliang.nan@gmail.com>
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



#ifndef PAINT_CANVAS_H
#define PAINT_CANVAS_H

#include <easy3d/core/types.h>
#include <easy3d/renderer/render_settings.h>

#include <memory>
#include <vector>

#include <QOpenGLWidget>
#include <QElapsedTimer>
#include <QOpenGLFunctions>

#include "tools/canvas.h"
#include "portable_present.h"
#include "text_overlay.h"


namespace easy3d {
    class Camera;
    class Model;
    class LinesDrawable;
    class TrianglesDrawable;
    class ModelPicker;
    class SurfaceMeshPicker;
    class PointCloudPicker;
    namespace graphics {
        class DrawableRenderer;
        class RenderDevice;
        struct DrawCommand;
        struct FrameImage;
    }
}

class QWidget;
class MainWindow;
class WalkThrough;

class PaintCanvas : public QOpenGLWidget, public QOpenGLFunctions, public easy3d::Canvas
{
       Q_OBJECT
public:
    explicit PaintCanvas(MainWindow* window);
    ~PaintCanvas() override;

    virtual std::string usage() const;

	// the actual samples received
	int samples() const { return samples_; }

    // Scaling factor for high DPI devices
    float dpiScaling() const { return dpi_scaling_; }

    const easy3d::vec4& backGroundColor() const { return background_color_; }
    void setBackgroundColor(const easy3d::vec4& c);

    void addModel(std::shared_ptr<easy3d::Model> model);
	void deleteModel(easy3d::Model* model);

	const std::vector< std::shared_ptr<easy3d::Model> >& models() const override { return models_; }
    easy3d::Model* currentModel();
	void setCurrentModel(easy3d::Model* m);

    // the camera
    easy3d::Camera* camera() override { return camera_.get(); }
    const easy3d::Camera* camera() const override { return camera_.get(); }
    // the walkthrough
    WalkThrough* walkThrough() { return walk_through_.get(); }
    const WalkThrough* walkThrough() const { return walk_through_.get(); }

	// moves the camera so that the 'model' is centered on the screen.
	// if 'model' is NULL, it centers the entire scene (all models).
	void fitScreen(const easy3d::Model* model);

    // adjusts the scene radius so all models, cameras (and camera path) are within the view frustum.
    void adjustSceneRadius();

    // Returns the coordinates of the 3D point located at pixel (x,y) on screen.
    // x, y: screen point expressed in pixel units with an origin in the upper left corner.
    // found: indicates whether a point was found or not.
    // NOTE: The scene is rendered on demand through the portable device, so this
    //       method does not depend on the contents of the Qt framebuffer. Use
    //       camera_coordinates_of() and world_coordinates_of() for offscreen
    //       Camera computations.
    //       The precision of the z-Buffer highly depends on how the z_near() and z_far()
    //       values are fitted to your scene. Loose boundaries will result in imprecision
    //       along the viewing direction.
    easy3d::vec3 pointUnderPixel(const QPoint& p, bool &found);

	/// \brief Take a snapshot of the screen and save it to an image file.
	/// \details This function renders the scene into a framebuffer and takes a snapshot of the framebuffer.
	///         It allow the snapshot image to have a dimension different from the viewer and it has no limit on the
	///         image size (if memory allows).
    /// \param w The required width of the snapshot image
    /// \param h The required height of the snapshot image
    /// \param samples The required number of samples for antialiased rendering (can be different from the default framebuffer).
    /// \param file_name The image file name
    /// \param back_ground Determines the background color. 0: current color; 1: white; 2: transparent.
    /// \param expand Expand the frustum to ensure the image aspect ratio.
    /// \return true on success and false otherwise.
	bool saveSnapshot(int w, int h, int samples, const QString& file_name, int back_ground = 1, bool expand = true);

    /// \brief Records the animation of a camera path.
    /// \details This function generates an animation from a camera path and renders the animation into a video (if
    ///         ffmpeg exists, otherwise into a sequence of images). It renders all frames of the animation into a
    ///         framebuffer and streams the framebuffer snapshots into a video file (or a set of images). The dimension
    ///         of the output video (or images) is the same as the viewer, i.e., you get exactly what we see in preview.
    /// \param file_name Specifies the file name of the video/images (in case of images, suffixes of unique indices
    ///         will be added to the file names).
    /// \param fps The desired frame rate.
    /// \param bitrate The desired bit rate in Mbps (i.e., M bits per second). Larger value for better quality but a
    ///         a larger file size.
    /// \param bk_white \c true to use a white background color, or use the current background color.
	void recordAnimation(const QString& file_name, int fps = 25, int bitrate = 10, bool bk_white = true);

public:

    const easy3d::RenderSettings &renderSettings() const { return render_settings_; }
    void setRenderSettings(const easy3d::RenderSettings &settings);
    void applyEffectParameters();

    bool aoEnabled() const { return render_settings_.ambient_occlusion.enabled; }
    void enableAo(bool b);

    bool shadowEnabled() const { return render_settings_.shadow.enabled; }
    void enableShadow(bool b);

    bool transparencyEnabled() const { return render_settings_.transparency.enabled; }
    void enableTransparency(bool b);

    bool eyeDomeLightingEnabled() const { return render_settings_.eye_dome_lighting; }
    void enableEyeDomeLighting(bool b);

public slots:
    // centers the entire scene to fit the screen region.
    void fitScreen();

    void showPrimitiveIDUnderMouse(bool);
    void showPrimitivePropertyUnderMouse(bool);
    void showCoordinatesUnderMouse(bool);

    void showEasy3DLogo(bool);
    void showFrameRate(bool);
    void showAxes(bool);

    void enableSelectModel(bool b) { allow_select_model_ = b; }
    bool isSelectModelEnabled() const { return allow_select_model_; }

    void invertSelection();
    void deleteSelectedPrimitives();

    void setPerspective(bool);
    void copyCamera();
    void pasteCamera();

public:
    /**
     * Save the viewer state (camera state, widget geometry, display flags... etc.) to a file.
     * \sa restoreState()
    */
    void saveState(std::ostream& os) const;
    /**
     * Restores the viewer state from a previously saved file.
     * A typically use case it calling this method in your init() before the viewer appears.
     * \sa saveState()
     */
    void restoreState(std::istream& is);

protected:

    /* Set up required OpenGL resources/state and then calls user-defined init().
     * This method is called once before the first call to paintGL() or resizeGL().
     * Note:
     *  - Overload init() instead of this method to modify specific OpenGL state;
     *  - The framebuffer is not yet available at this stage.
     */
    void initializeGL() override;

    /* User-defined initialization method.
     * This method is called within initializeGL() and should be overloaded to
     * initialize OpenGL flags/resources, e.g.,
     *  - OpenGL state modification;
     *  - shader program/texture/VAOs creation;
     *  - camera initialization;
     *  - previous viewer state restoration;
     *  - ...
     * All OpenGL specific initializations must be done in this method.
     * OpenGL context is not yet available in your viewer constructor.
     * NOTE:
     *  - If you derive you own viewer from this class, don't forget to call
     *    Viewer::init() at the beginning of your inherited function.
     *  - Do not call updateGL() in this method (resulting in an infinite loop).
     */
    virtual void init();

    /* Sets up the OpenGL viewport, projection, etc. Gets called whenever the
	 * widget has been resized (and also when it is shown for the first time
	 * because all newly created widgets get a resize event automatically).
     * If you overload this method, first call the inherited method in which
     * the projection matrix is updated.
     */
    void resizeGL(int width, int height) override;

    /* Renders the current frame. The scene is assembled as portable draw commands,
     * submitted to the active RenderDevice, and blitted into the Qt-owned widget.
     * Override draw() to customize the submitted frame.
     */
    void paintGL() override;

    /* The core method of the viewer, that renders and presents the scene.
     */
    virtual void draw();

    // OpenGL resources (e.g., shaders, textures, VAOs) can only be destroyed when
    // there exists a valid rendering context. It is (usually) a bad idea to
    // clean up OpenGL in a destructor because the OpenGL context may not exist
    // (e.g., destroyed already) or the visible one is not *current*. This
    // cleanup() function is to ensure you have a valid rendering context.
    // See also init().
    // NOTE: Don't forget to call Viewer::cleanup() at the end of your
    //		 inherited function.
    void cleanup();

signals:
    /*! Signal emitted at the end of the paintGL() method, when frame is drawn.
        Can be used to notify an image grabbing process that the image is ready. A typical example is to
        connect this signal to the saveSnapshot() method, so that a (numbered) snapshot is generated after
        each new display, in order to create a movie:
        \code
        connect(viewer, SIGNAL(drawFinished()), SLOT(saveSnapshot()));
        \endcode
     */
    void drawFinished();

protected:
    void mousePressEvent(QMouseEvent *) override;    // Mouse button press event handler
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;  // Mouse button release event handler
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;         // Mouse scroll event handler
    void keyPressEvent(QKeyEvent *) override;        // Keyboard press event handler.
    void keyReleaseEvent(QKeyEvent *) override;      // Keyboard press event handler.
    void timerEvent(QTimerEvent *) override;
    void closeEvent(QCloseEvent *) override;

protected:
    void createCornerAxes();
    void appendCornerAxes(std::vector<easy3d::graphics::DrawCommand> &commands, std::uint32_t id,
                          unsigned width, unsigned height, float pixel_scale);
    void appendPickedFaceAndItsVerticesIDs(std::vector<easy3d::graphics::DrawCommand> &commands,
                                           unsigned width, unsigned height, float pixel_scale);
    void appendPickedVertexID(std::vector<easy3d::graphics::DrawCommand> &commands,
                              unsigned width, unsigned height, float pixel_scale);

    bool buildCommands(const easy3d::Camera &camera, std::vector<easy3d::graphics::DrawCommand> &commands,
                       unsigned width, unsigned height, float pixel_scale, bool include_hud);
    void appendSettingsEffects(std::vector<easy3d::graphics::DrawCommand> &commands, const easy3d::Camera &camera,
                               unsigned width, unsigned height) const;
    void appendClippingGuide(std::vector<easy3d::graphics::DrawCommand> &commands, const easy3d::Camera &camera,
                             unsigned width, unsigned height) const;
    void appendHudCommands(std::vector<easy3d::graphics::DrawCommand> &commands, const easy3d::Camera &camera,
                           unsigned width, unsigned height, float pixel_scale);
    easy3d::graphics::TransparencyMethod effectiveTransparencyMethod() const;
    easy3d::graphics::RenderOptions renderOptions(const easy3d::vec4 &background, unsigned samples,
                                                  easy3d::graphics::FrameReadback readback) const;
    easy3d::graphics::FrameImage renderFrame(const easy3d::Camera &camera, unsigned width, unsigned height,
                                             const easy3d::vec4 &background, unsigned samples,
                                             bool include_hud);
    void presentPortable(const easy3d::graphics::FrameImage &frame);

protected:
    MainWindow* window_;
    std::unique_ptr<WalkThrough> walk_through_;

    QElapsedTimer timer_;
    std::unique_ptr<TextOverlay> texter_;

    bool show_easy3d_logo_;
    bool show_frame_rate_;

    float  dpi_scaling_;
    int    samples_;

    std::unique_ptr<easy3d::Camera> camera_;
    easy3d::vec4	background_color_;

    Qt::MouseButton pressed_button_;
    Qt::KeyboardModifiers   modifiers_;
    QPoint  mouse_current_pos_;    // mouse pos when moving
    QPoint  mouse_pressed_pos_;     // mouse pos when pressed
    int pressed_key_;

    bool show_manip_sphere_;

    //----------------- viewer data -------------------

    // corner axes
    std::shared_ptr<easy3d::TrianglesDrawable> drawable_axes_;

    std::unique_ptr<easy3d::graphics::DrawableRenderer> drawable_renderer_;
    std::unique_ptr<easy3d::graphics::RenderDevice> device_;
    mapple_qt::PortablePresenter presenter_;

    std::unique_ptr<easy3d::ModelPicker> model_picker_;
    bool    allow_select_model_;
    std::unique_ptr<easy3d::SurfaceMeshPicker> surface_mesh_picker_;
    int     picked_face_index_;
    std::unique_ptr<easy3d::PointCloudPicker> point_cloud_picker_;
    int     picked_vertex_index_;
    bool    show_primitive_id_under_mouse_;
    bool    show_primitive_property_under_mouse_;
    bool    show_coordinates_under_mouse_;

    std::vector< std::shared_ptr<easy3d::Model> > models_;
    int model_idx_;

    //----------------- filters -------------------

    easy3d::RenderSettings render_settings_;
};


#endif // PAINT_CANVAS_H

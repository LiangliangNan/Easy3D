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


#include <easy3d/gui/picker_surface_mesh.h>
#include <easy3d/renderer/transform.h>
#include <easy3d/renderer/manipulator.h>
#include <easy3d/renderer/clipping_plane.h>
#include <easy3d/renderer/render_device.h>
#include <easy3d/util/logging.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <easy3d/renderer/renderer.h>
#include <easy3d/renderer/drawable_triangles.h>

namespace easy3d {
namespace {
    // Every triangles drawable of a model shows faces: the standard 'faces' drawable, one
    // drawable per OBJ material, or a polyhedral mesh's border and interior. A pick reaches
    // all of them, and the drawable owning the nearest triangle wins.
    std::vector<std::shared_ptr<TrianglesDrawable>> face_drawables(SurfaceMesh* model) {
        std::vector<std::shared_ptr<TrianglesDrawable>> result;
        auto* renderer=model->renderer();
        if(!renderer || !renderer->is_visible()) return result;
        for(const auto& drawable:renderer->triangles_drawables()) result.push_back(drawable);
        if(result.empty()) LOG(WARNING) << "surface mesh doesn't have a TrianglesDrawable";
        return result;
    }

    // The rasterized primitive ID maps back through the face's triangle range.
    SurfaceMesh::Face face_from_primitive(SurfaceMesh* model,std::uint32_t primitive) {
        const auto ranges=model->get_face_property<std::pair<int,int>>("f:triangle_range");
        if(ranges) for(auto face:model->faces()) {
            const auto range=ranges[face];
            if(range.first>=0 && range.second>=range.first &&
               primitive>=std::uint32_t(range.first) && primitive<=std::uint32_t(range.second)) return face;
        }
        return SurfaceMesh::Face();
    }

    // Region membership with the region boundary included: the closing distance
    // tolerance admits points that the even-odd crossing test reports as outside.
    bool inside_polygon(const Polygon2& polygon,const vec2& p) {
        if(polygon.contains(p)) return true;
        for(size_t i=0,j=polygon.size()-1;i<polygon.size();j=i++)
            if(Segment2(polygon[j],polygon[i]).squared_distance(p)<=1e-8f) return true;
        return false;
    }

    // Shared region contract: finite points describing a non-degenerate area.
    bool valid_region(const Polygon2& polygon) {
        if(polygon.size()<3) return false;
        for(const auto& p:polygon) if(!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
        return polygon.area()>1e-8f;
    }

    // Even-odd fill spans of the polygon at one scanline, x-sorted. Pixel centers never
    // coincide with a lasso edge, so the rasterized region needs no boundary tolerance
    // (the CPU through-selection keeps it for projected vertex coordinates).
    void row_spans(const Polygon2& polygon,float y,std::vector<float>& crossings,
                   std::vector<std::pair<float,float>>& spans) {
        crossings.clear();
        spans.clear();
        for(size_t i=0,j=polygon.size()-1;i<polygon.size();j=i++) {
            const vec2& a=polygon[j];const vec2& b=polygon[i];
            if(((a.y<=y)&&(y<b.y))||((b.y<=y)&&(y<a.y)))
                crossings.push_back(a.x+(y-a.y)*(b.x-a.x)/(b.y-a.y));
        }
        std::sort(crossings.begin(),crossings.end());
        for(size_t k=0;k+1<crossings.size();k+=2) spans.emplace_back(crossings[k],crossings[k+1]);
    }

    bool in_spans(const std::vector<std::pair<float,float>>& spans,float x) {
        for(const auto& span:spans) if(x>=span.first && x<span.second) return true;
        return false;
    }

    // Maps rasterized triangle IDs to their source faces through f:triangle_range,
    // the same index a single-pixel pick decodes.
    std::vector<SurfaceMesh::Face> faces_from_primitives(SurfaceMesh* model,std::vector<std::uint32_t> primitives) {
        std::vector<SurfaceMesh::Face> result;
        const auto ranges=model->get_face_property<std::pair<int,int>>("f:triangle_range");
        if(!ranges || primitives.empty()) return result;
        std::sort(primitives.begin(),primitives.end());
        primitives.erase(std::unique(primitives.begin(),primitives.end()),primitives.end());
        for(auto face:model->faces()) {
            const auto range=ranges[face];
            if(range.first<0 || range.second<range.first) continue;
            const auto hit=std::lower_bound(primitives.begin(),primitives.end(),std::uint32_t(range.first));
            if(hit!=primitives.end() && int(*hit)<=range.second) result.push_back(face);
        }
        return result;
    }
}

SurfaceMeshPicker::SurfaceMeshPicker(const Camera* cam):Picker(cam),hit_resolution_(15) {}

std::size_t SurfaceMeshPicker::face_commands(
        const std::vector<std::shared_ptr<TrianglesDrawable>>& drawables,
        std::vector<graphics::DrawCommand>& commands,std::vector<TrianglesDrawable*>& shown) {
    for(const auto& drawable:drawables) {
        if(!drawable->is_visible()) continue;
        commands.push_back(draw_command(drawable,unsigned(shown.size())));
        shown.push_back(drawable.get());
    }
    return commands.size();
}

SurfaceMesh::Face SurfaceMeshPicker::pick_face(SurfaceMesh* model,int x,int y) {
    picked_face_=SurfaceMesh::Face();picked_model_=nullptr;picked_point_=vec3(0);
    picked_x_=picked_y_=-1;
    if(!model || x<0 || y<0 || x>=camera()->screen_width() || y>=camera()->screen_height()) return picked_face_;
    const auto drawables=face_drawables(model);
    if(drawables.empty()) return picked_face_;
    picked_face_=pick_face_impl(model,drawables,x,y);
    if(picked_face_.is_valid()) {
        picked_model_=model;
        picked_x_=x;picked_y_=y;
    }
    return picked_face_;
}

SurfaceMesh::Vertex SurfaceMeshPicker::pick_vertex(SurfaceMesh* model,int x,int y) {
    return pick_vertex(model,pick_face(model,x,y),x,y);
}
SurfaceMesh::Vertex SurfaceMeshPicker::pick_vertex(SurfaceMesh* model,SurfaceMesh::Face face,int x,int y) {
    SurfaceMesh::Vertex result;
    if(!model || model!=picked_model_ || face!=picked_face_ || !model->is_valid(face) || model->is_deleted(face)) return result;
    const mat4 transform=model->manipulator()?model->manipulator()->matrix():mat4::identity();
    double closest=double(hit_resolution_)*hit_resolution_;
    for(auto vertex:model->vertices(face)) {
        const auto p=camera()->projected_coordinates_of(transform*model->position(vertex));
        if(!std::isfinite(p.x) || !std::isfinite(p.y) || p.z<0 || p.z>=1) continue;
        const double distance=distance2(vec2(p),vec2(float(x),float(y)));
        if(distance<closest) {closest=distance;result=vertex;}
    }
    return result;
}
SurfaceMesh::Halfedge SurfaceMeshPicker::pick_edge(SurfaceMesh* model,int x,int y) {
    return pick_edge(model,pick_face(model,x,y),x,y);
}
SurfaceMesh::Halfedge SurfaceMeshPicker::pick_edge(SurfaceMesh* model,SurfaceMesh::Face face,int x,int y) {
    SurfaceMesh::Halfedge result;
    if(!model || model!=picked_model_ || face!=picked_face_ || !model->is_valid(face) || model->is_deleted(face)) return result;
    const mat4 transform=model->manipulator()?model->manipulator()->matrix():mat4::identity();
    double closest=double(hit_resolution_)*hit_resolution_;
    for(auto edge:model->halfedges(face)) {
        const auto a=camera()->projected_coordinates_of(transform*model->position(model->source(edge)));
        const auto b=camera()->projected_coordinates_of(transform*model->position(model->target(edge)));
        if(!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y) ||
           a.z<0 || a.z>=1 || b.z<0 || b.z>=1 || distance2(vec2(a),vec2(b))<1e-12f) continue;
        const double distance=Segment2(vec2(a),vec2(b)).squared_distance(vec2(float(x),float(y)));
        if(distance<closest) {closest=distance;result=edge;}
    }
    return result;
}
SurfaceMesh::Face SurfaceMeshPicker::picked_face() const {return picked_face_;}

vec3 SurfaceMeshPicker::picked_point(SurfaceMesh* model,SurfaceMesh::Face face,int x,int y) const {
    if(!model || model!=picked_model_ || face!=picked_face_ || !model->is_valid(face) || model->is_deleted(face) ||
       x!=picked_x_ || y!=picked_y_) return vec3(0);
    return picked_point_;
}
std::vector<SurfaceMesh::Face> SurfaceMeshPicker::pick_faces(SurfaceMesh* model,const Rect& rect) {
    Polygon2 polygon;
    polygon.push_back(vec2(rect.left(),rect.top()));polygon.push_back(vec2(rect.right(),rect.top()));
    polygon.push_back(vec2(rect.right(),rect.bottom()));polygon.push_back(vec2(rect.left(),rect.bottom()));
    return pick_faces(model,polygon);
}
std::vector<SurfaceMesh::Face> SurfaceMeshPicker::pick_faces(SurfaceMesh* model,const Polygon2& polygon) {
    std::vector<SurfaceMesh::Face> result;
    if(!model || !valid_region(polygon)) return result;
    return pick_visible_faces(model,polygon);
}
std::vector<SurfaceMesh::Face> SurfaceMeshPicker::pick_faces_CPU(SurfaceMesh* model,const Rect& rect) {
    Polygon2 polygon;
    polygon.push_back(vec2(rect.left(),rect.top()));polygon.push_back(vec2(rect.right(),rect.top()));
    polygon.push_back(vec2(rect.right(),rect.bottom()));polygon.push_back(vec2(rect.left(),rect.bottom()));
    return pick_faces_CPU(model,polygon);
}
std::vector<SurfaceMesh::Face> SurfaceMeshPicker::pick_faces_CPU(SurfaceMesh* model,const Polygon2& polygon) {
    std::vector<SurfaceMesh::Face> result;
    if(!model || !valid_region(polygon)) return result;
    const mat4 transform=model->manipulator()?model->manipulator()->matrix():mat4::identity();
    const auto mvp=camera()->model_view_projection_matrix()*transform;
    const auto& points=model->points();std::vector<unsigned char> selected(points.size(),0);
    const auto* clipping=ClippingPlane::instance();
    // Byte flags avoid vector<bool>'s shared-word writes under OpenMP.
#pragma omp parallel for
    for(int i=0;i<static_cast<int>(points.size());++i) {
        const vec4 clip=mvp*vec4(points[i],1);
        if(!std::isfinite(clip.x) || !std::isfinite(clip.y) || !std::isfinite(clip.z) || !std::isfinite(clip.w) || clip.w<=0 ||
           clip.x < -clip.w || clip.x > clip.w || clip.y < -clip.w || clip.y > clip.w || clip.z < -clip.w || clip.z>=clip.w) continue;
        if(clipping->is_enabled()) {
            const auto world=transform*points[i];const auto d=dot(clipping->normal(),world-clipping->center());
            if(d>0 || (clipping->cross_section() && d < -clipping->cross_section_width()*clipping->scene_radius())) continue;
        }
        const int viewport[] = {0,0,camera()->screen_width(),camera()->screen_height()};
        const vec2 p = vec2(transform::project(points[i],mvp,viewport,false));
        selected[i]=inside_polygon(polygon,p);
    }
    for(auto face:model->faces()) {
        bool inside=true;for(auto vertex:model->vertices(face)) inside=inside && selected[vertex.idx()];
        if(inside) result.push_back(face);
    }
    return result;
}

std::vector<SurfaceMesh::Face> SurfaceMeshPicker::pick_visible_faces(SurfaceMesh* model,const Polygon2& polygon) {
    std::vector<SurfaceMesh::Face> result;
    const auto drawables=face_drawables(model);
    const int width=camera()->screen_width(),height=camera()->screen_height();
    if(width<=0 || height<=0) return result;
    // Every visible face drawable is one command with its own object ID, so a pixel names
    // the drawable whose triangle is nearest.
    std::vector<graphics::DrawCommand> commands;
    std::vector<TrianglesDrawable*> shown;
    if(!face_commands(drawables,commands,shown)) return result;
    // Only the region's bounding rectangle is read back; pixels outside the polygon
    // are rejected on the CPU, so the polygon may be concave or self-crossing.
    const auto bounds=polygon.bbox();
    const vec2 bmin=bounds.min_point(),bmax=bounds.max_point();
    const int x0=std::max(0,std::min(width-1,int(std::floor(bmin.x))));
    const int y0=std::max(0,std::min(height-1,int(std::floor(bmin.y))));
    const int x1=std::max(0,std::min(width-1,int(std::ceil(bmax.x))));
    const int y1=std::max(0,std::min(height-1,int(std::ceil(bmax.y))));
    if(x1<x0 || y1<y0) return result;
    const int region_width=x1-x0+1,region_height=y1-y0+1;
    const auto ids=render_device().sample_ids(std::uint32_t(width),std::uint32_t(height),commands,
                                              std::uint32_t(x0),std::uint32_t(y0),
                                              std::uint32_t(region_width),std::uint32_t(region_height));
    std::vector<int> faces;
    std::vector<std::uint32_t> unmapped;
    std::vector<float> crossings;
    std::vector<std::pair<float,float>> spans;
    for(int row=0;row<region_height;++row) {
        row_spans(polygon,float(y0+row)+.5f,crossings,spans);
        for(int col=0;col<region_width;++col) {
            const auto& id=ids[std::size_t(row)*region_width+col];
            // An object ID names a submitted command; background and overlays keep the
            // cleared ID. UINT32_MAX primitive means provenance is unavailable.
            if(id.object>=commands.size() || id.primitive==UINT32_MAX) continue;
            if(!in_spans(spans,float(x0+col)+.5f)) continue;
            // Each material part numbers its own triangles, so the face is resolved through
            // the drawable that produced the pixel.
            const auto& source=shown[id.object]->cpu_buffers().source_faces;
            SurfaceMesh::Face face;
            if(id.primitive<source.size() && source[id.primitive]>=0) {
                const SurfaceMesh::Face f(source[id.primitive]);
                if(model->is_valid(f) && !model->is_deleted(f)) face=f;
            }
            if(face.is_valid()) faces.push_back(face.idx());
            else unmapped.push_back(id.primitive);
        }
    }
    for(auto face:faces_from_primitives(model,std::move(unmapped))) faces.push_back(face.idx());
    std::sort(faces.begin(),faces.end());
    faces.erase(std::unique(faces.begin(),faces.end()),faces.end());
    for(int face:faces) result.emplace_back(face);
    return result;
}

    SurfaceMesh::Face SurfaceMeshPicker::pick_face_impl(SurfaceMesh* model,
            const std::vector<std::shared_ptr<TrianglesDrawable>>& drawables,int x,int y) {
        if(drawables.empty()) return SurfaceMesh::Face();
        const int width=camera()->screen_width(),height=camera()->screen_height();
        if(width<=0 || height<=0) return SurfaceMesh::Face();
        // The backend RenderDevice repeats the same rasterized ID/depth pass and
        // returns the object ID, primitive ID, and depth of the sampled pixel.
        std::vector<graphics::DrawCommand> commands;
        std::vector<TrianglesDrawable*> shown;
        if(!face_commands(drawables,commands,shown)) return SurfaceMesh::Face();
        const auto sample=render_device().sample_pixel(std::uint32_t(width),std::uint32_t(height),
                                                       commands,std::uint32_t(x),std::uint32_t(y));
        // An object ID names a submitted command; a background pixel keeps the cleared ID.
        if(sample.id.object>=commands.size() || sample.depth>=1) return SurfaceMesh::Face();
        const std::uint32_t primitive=sample.id.primitive;
        SurfaceMesh::Face face;
        const auto& faces=shown[sample.id.object]->cpu_buffers().source_faces;
        if(primitive<faces.size() && faces[primitive]>=0) {
            const SurfaceMesh::Face f(faces[primitive]);
            if(model->is_valid(f) && !model->is_deleted(f)) face=f;
        }
        // Source provenance is invalidated by buffer edits; the face ranges stay valid
        // for the unchanged draw order.
        if(!face.is_valid()) face=face_from_primitive(model,primitive);
        if(face.is_valid()) picked_point_=camera()->unprojected_coordinates_of(vec3(x+.5f,y+.5f,sample.depth));
        return face;
    }
} // namespace easy3d

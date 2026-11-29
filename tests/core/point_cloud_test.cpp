// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/fileio/point_cloud_io.h>
#include <easy3d/fileio/point_cloud_io_ptx.h>
#include <fstream>
#include <memory>
#include <type_traits>
using namespace easy3d;
static_assert(!std::is_copy_constructible<io::PointCloudIO_ptx>::value,"PTX readers must own their stream exclusively");
static_assert(!std::is_copy_assignable<io::PointCloudIO_ptx>::value,"PTX readers must not share their stream");
int main() { return test::run("point cloud properties, deletion and I/O",[] {
    PointCloud cloud;auto color=cloud.add_vertex_property<vec3>("v:color");
    for(int i=0;i<10;++i) {auto v=cloud.add_vertex(vec3(float(i),0,0));color[v]=vec3(1,0,0);}
    test::require(cloud.n_vertices()==10,"vertex insertion failed");
    PointCloud copy(cloud);cloud.delete_vertex(PointCloud::Vertex(3));cloud.collect_garbage();
    test::require(cloud.n_vertices()==9 && cloud.points().size()==9,"deleted vertices survived garbage collection");
    test::require(copy.n_vertices()==10,"copy shared mutable topology");
    for(auto v:cloud.vertices()) test::require(color[v]==vec3(1,0,0),"property lost during compaction");
    std::unique_ptr<BasePropertyArray> cloned(color.array().clone());
    std::unique_ptr<BasePropertyArray> empty(color.array().empty_clone());
    test::require(cloned && cloned.get()!=&color.array() && empty && empty.get()!=&color.array(),"property clone ownership differs");
    auto* cloned_color=dynamic_cast<PropertyArray<vec3>*>(cloned.get());
    auto* empty_color=dynamic_cast<PropertyArray<vec3>*>(empty.get());
    test::require(cloned_color && cloned_color->vector().size()==color.vector().size() && empty_color && empty_color->vector().empty(),"property clone contents differ");
    (*cloned_color)[0]=vec3(0,1,0);
    test::require(color[PointCloud::Vertex(0)]==vec3(1,0,0),"property clone shared mutable storage");
    test::require(PointCloudIO::save("cloud.ply",&cloud),"point cloud save failed");
    auto loaded=PointCloudIO::load("cloud.ply");
    test::require(loaded && loaded->n_vertices()==9,"point cloud round trip failed");
    test::require(!PointCloudIO::load("__easy3d_missing__/cloud.ply"),"failed point cloud load did not return null");
    for(size_t i=0;i<cloud.points().size();++i) test::require(loaded->points()[i]==cloud.points()[i],"I/O changed coordinates");
    {
        std::ofstream output("scan.ptx");
        output<<"2\n1\n0 0 0\n1 0 0\n0 1 0\n0 0 1\n"
                 "1 0 0 0\n0 1 0 0\n0 0 1 0\n0 0 0 1\n"
                 "0 0 0 0.5 255 0 0\n1 0 0 0.5 0 255 0\n";
    }
    io::PointCloudIO_ptx reader("scan.ptx");
    auto scan=reader.load_next();
    test::require(scan && scan->n_vertices()==2,"PTX scan loading failed");
    std::weak_ptr<PointCloud> scan_lifetime=scan;
    auto retained_scan=scan;
    scan.reset();
    test::require(!scan_lifetime.expired() && retained_scan->n_vertices()==2,"PTX loading did not return shared ownership");
    retained_scan.reset();
    test::require(scan_lifetime.expired(),"PTX scan ownership leaked");
    test::require(reader.load_next()==nullptr,"PTX reader did not reach end of file");
}); }

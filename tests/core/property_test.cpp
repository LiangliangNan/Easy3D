// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/property.h>
#include <easy3d/core/point_cloud.h>
#include <easy3d/core/model.h>

using namespace easy3d;

int main() { return test::run("property arrays, vertex deletion and model bounds",[] {
    // --- a transfer must not underflow a destination that cannot hold the source
    PropertyArray<float> source("p:x"), destination("p:x");
    source.resize(4);
    destination.resize(2);
    for (int i=0; i<4; ++i)
        source[i] = float(i+1);
    destination[0] = -1.f;
    destination[1] = -2.f;
    test::require(!destination.transfer(source),"a transfer into a smaller array must fail");
    test::require(destination[0]==-1.f && destination[1]==-2.f,"a rejected transfer must not modify the destination");

    // --- the raw pointer of an empty array is null, not the address of element 0
    PropertyArray<int> empty("p:i");
    test::require(empty.data()==nullptr,"the data pointer of an empty array must be null");

    // --- deleting an invalid or already deleted vertex must not change the cloud
    PointCloud cloud;
    auto vertex = cloud.add_vertex(vec3(0,0,0));
    cloud.delete_vertex(PointCloud::Vertex());
    test::require(cloud.n_vertices()==1,"deleting an invalid vertex changed the cloud");
    cloud.delete_vertex(vertex);
    test::require(cloud.n_vertices()==0,"deleting a vertex failed");
    cloud.delete_vertex(vertex);
    test::require(cloud.n_vertices()==0,"deleting a vertex twice underflowed the vertex count");

    // --- a failed recompute must not leave the bounds marked as known
    PointCloud model;
    model.add_vertex(vec3(1,2,3));
    test::require(model.bounding_box(true).is_valid(),"the bounds of a non-empty model must be valid");
    model.clear();
    test::require(!model.bounding_box(true).is_valid(),"recomputing the bounds of an emptied model must be invalid");
    model.add_vertex(vec3(5,5,5));
    test::require(model.bounding_box().is_valid(),"adding geometry after an empty recompute must produce bounds");
    test::require(model.bounding_box().max_point().x==5,"the recomputed bounds must include the new vertex");

    // --- copy_properties() must not add a second property with a name that already exists, even when
    //     the source array of that name has another type (get_property(name) could only return one)
    {
        PropertyContainer a, b;
        a.arrays().push_back(new PropertyArray<float>("p:x"));
        b.arrays().push_back(new PropertyArray<vec3>("p:x"));
        test::require(a.arrays().size() == 1, "the container must have exactly one property");
        a.copy_properties(b);
        test::require(a.arrays().size() == 1,
                      "copy_properties must not create a second property with an existing name");
    }
}); }

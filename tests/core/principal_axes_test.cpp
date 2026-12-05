// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/principal_axes.h>
#include <cmath>
#include <vector>
using namespace easy3d;

namespace {
    const double tolerance = 1e-9;

    void close_to(double actual, double expected, const char *message) {
        test::require(std::abs(actual - expected) <= tolerance, message);
    }

    // axes are defined up to their sign, so only the direction is compared
    void close_direction(const dvec3 &actual, const dvec3 &expected, const char *message) {
        close_to(length(actual), 1.0, message);
        test::require(std::abs(dot(actual, expected)) > 1.0 - 1e-9, message);
    }

    // Points spread along a non-trivial orthonormal basis, so the covariance matrix is dense and its axes
    // cannot be read off the diagonal. Point k is repeated at +-spread along direction k, which gives the
    // variance (k + 1).
    template<int N>
    void check_rotated_covariance() {
        // a deterministic orthonormal basis (a DCT-II matrix), none of whose directions is axis-aligned
        const double pi = std::acos(-1.0);
        std::vector<Vec<N, double> > directions;
        for (int k = 0; k < N; ++k) {
            Vec<N, double> v(0.0);
            const double scale = std::sqrt((k == 0 ? 1.0 : 2.0) / N);
            for (int c = 0; c < N; ++c)
                v[c] = scale * std::cos(pi * (double(c) + 0.5) * double(k) / N);
            directions.push_back(v);
        }
        // the expectations below are only meaningful if this basis really is orthonormal
        for (int i = 0; i < N; ++i) {
            close_to(length(directions[i]), 1.0, "the test's own basis is not normalized");
            for (int j = 0; j < N; ++j)
                close_to(dot(directions[i], directions[j]), i == j ? 1.0 : 0.0,
                         "the test's own basis is not orthogonal");
        }

        Vec<N, double> center(0.0);
        for (int c = 0; c < N; ++c)
            center[c] = 0.5 + double(c); // away from the origin, so a center mistake cannot pass unnoticed

        PrincipalAxes<N> pca;
        pca.begin();
        for (int k = 0; k < N; ++k) {
            const double spread = std::sqrt(double(k + 1) * N); // two points give spread^2 / N = k + 1
            pca.add(center + spread * directions[k]);
            pca.add(center - spread * directions[k]);
        }
        pca.end();

        for (int c = 0; c < N; ++c)
            close_to(pca.template center<double>()[c], center[c], "the center of a rotated set is wrong");
        for (int i = 0; i < N; ++i) {
            close_to(pca.eigen_value(i), double(N - i), "the eigenvalues of a rotated set are wrong");
            const Vec<N, double> axis = pca.template axis<double>(i);
            const Vec<N, double> &expected = directions[N - 1 - i]; // a direction and its opposite are one axis
            const double sign = dot(axis, expected) < 0.0 ? -1.0 : 1.0;
            for (int c = 0; c < N; ++c)
                close_to(axis[c], sign * expected[c], "a principal axis of a rotated set is wrong");
        }
    }
}

int main() { return test::run("principal axes of 2D and 3D point sets",[] {
    // an axis-aligned cross: the covariance is diag(a^2/3, b^2/3, c^2/3)
    {
        const double a = 1.0, b = 2.0, c = 3.0;
        const double points[6][3] = {{a, 0, 0}, {-a, 0, 0}, {0, b, 0}, {0, -b, 0}, {0, 0, c}, {0, 0, -c}};
        PrincipalAxes<3> pca;
        pca.begin();
        for (const auto &p : points)
            pca.add(dvec3(p[0], p[1], p[2]));
        pca.end();
        close_to(pca.center<double>().x, 0.0, "a symmetric cross does not have its center at the origin");
        close_to(pca.center<double>().y, 0.0, "a symmetric cross does not have its center at the origin");
        close_to(pca.center<double>().z, 0.0, "a symmetric cross does not have its center at the origin");
        close_to(pca.eigen_value(0), c * c / 3.0, "the largest eigenvalue is wrong");
        close_to(pca.eigen_value(1), b * b / 3.0, "the middle eigenvalue is wrong");
        close_to(pca.eigen_value(2), a * a / 3.0, "the smallest eigenvalue is wrong");
        close_direction(pca.axis<double>(0), dvec3(0, 0, 1), "the largest axis is not z");
        close_direction(pca.axis<double>(1), dvec3(0, 1, 0), "the middle axis is not y");
        close_direction(pca.axis<double>(2), dvec3(1, 0, 0), "the smallest axis is not x");
    }

    // the 2D case: the covariance is diag(2, 1/2)
    {
        PrincipalAxes<2> pca;
        pca.begin();
        const double points[4][2] = {{2, 0}, {-2, 0}, {0, 1}, {0, -1}};
        for (const auto &p : points)
            pca.add(dvec2(p[0], p[1]));
        pca.end();
        close_to(pca.center<double>().x, 0.0, "the 2D center is wrong");
        close_to(pca.center<double>().y, 0.0, "the 2D center is wrong");
        close_to(pca.eigen_value(0), 2.0, "the 2D largest eigenvalue is wrong");
        close_to(pca.eigen_value(1), 0.5, "the 2D smallest eigenvalue is wrong");
        test::require(std::abs(pca.axis<double>(0).x) > 1.0 - 1e-9 && std::abs(pca.axis<double>(1).y) > 1.0 - 1e-9,
                      "the 2D axes are not aligned with x and y");
    }

    // points on a plane: the smallest axis is the plane normal, and the axes are orthonormal
    {
        const dvec3 normal = normalize(dvec3(1, 2, 3));
        const dvec3 u = normalize(cross(normal, dvec3(0, 0, 1)));
        const dvec3 v = cross(normal, u);
        PrincipalAxes<3> pca;
        pca.begin();
        for (int i = -3; i <= 3; ++i)
            for (int j = -3; j <= 3; ++j)
                pca.add(u * double(i) + v * double(j));
        pca.end();
        test::require(pca.eigen_value(2) >= 0.0, "a planar set reported a negative eigenvalue");
        test::require(pca.eigen_value(2) < 1e-12, "a planar set has a non-zero thickness");
        close_direction(pca.axis<double>(2), normal, "the smallest axis is not the plane normal");
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                close_to(dot(pca.axis<double>(i), pca.axis<double>(j)), i == j ? 1.0 : 0.0,
                         "the axes are not orthonormal");
    }

    // weights move the center and the covariance
    {
        PrincipalAxes<3> pca;
        pca.begin();
        pca.add(dvec3(0, 0, 0), 0.5);
        pca.add(dvec3(0, 0, 0), 0.5);
        pca.add(dvec3(2, 0, 0), 1.5);
        pca.add(dvec3(2, 0, 0), 1.5);
        pca.end();
        close_to(pca.center<double>().x, 1.5, "the weighted center is wrong");
        // total weight 4: (1*1.5^2 + 3*0.5^2) / 4 = 0.75
        close_to(pca.eigen_value(0), 0.75, "the weighted covariance is wrong");
    }

    // the range overload matches calling add() per point, and float/int points are accepted
    {
        const std::vector<dvec3> points{{0, 0, 0}, {1, 0, 0}, {0, 2, 0}, {0, 0, 3}, {1, 2, 3}};
        PrincipalAxes<3> range;
        range.begin();
        range.add(points.begin(), points.end());
        range.end();
        PrincipalAxes<3> loop;
        loop.begin();
        for (const auto &p : points)
            loop.add(p);
        loop.end();
        close_to(range.eigen_value(0), loop.eigen_value(0), "the range overload differs from add(p)");
        close_to(range.center<double>().x, loop.center<double>().x, "the range overload differs from add(p)");

        PrincipalAxes<3> floats;
        floats.begin();
        floats.add(vec3(1, 2, 3));
        floats.add(ivec3(3, 2, 1));
        floats.end();
        close_to(floats.center<double>().x, 2.0, "float and integer points are not accumulated correctly");
        close_to(floats.center<double>().y, 2.0, "float and integer points are not accumulated correctly");
    }

    // a fresh object, or one between begin() and end(), already reports a valid basis rather than zeros
    {
        PrincipalAxes<3> fresh;
        close_direction(fresh.axis<double>(0), dvec3(1, 0, 0), "a fresh object does not report a valid basis");
        close_to(fresh.eigen_value(0), 1.0, "a fresh object does not report the fallback eigenvalues");
        fresh.begin();
        close_direction(fresh.axis<double>(1), dvec3(0, 1, 0), "begin() left an invalid basis behind");
    }

    // a single point is not enough to define the axes: the standard basis is reported
    {
        PrincipalAxes<3> pca;
        pca.begin();
        pca.add(dvec3(1, 2, 3));
        pca.end();
        close_to(pca.center<double>().x, 1.0, "the center of a single point is wrong");
        close_to(pca.center<double>().y, 2.0, "the center of a single point is wrong");
        close_to(pca.center<double>().z, 3.0, "the center of a single point is wrong");
        close_direction(pca.axis<double>(0), dvec3(1, 0, 0), "a single point did not fall back to the standard basis");
        close_to(pca.eigen_value(0), 1.0, "the fallback eigenvalues are not 1");
    }

    // no point, or only zero weights: the center is zero rather than a division by zero
    {
        PrincipalAxes<3> empty;
        empty.begin();
        empty.end();
        const dvec3 c = empty.center<double>();
        test::require(std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z),
                      "a set without points produced a non-finite center");
        close_to(c.x, 0.0, "a set without points produced a non-zero center");
        close_direction(empty.axis<double>(0), dvec3(1, 0, 0), "a set without points did not fall back to the standard basis");

        PrincipalAxes<3> zero_weight;
        zero_weight.begin();
        zero_weight.add(dvec3(1, 2, 3), 0.0);
        zero_weight.end();
        const dvec3 cz = zero_weight.center<double>();
        test::require(std::isfinite(cz.x) && std::isfinite(cz.y) && std::isfinite(cz.z),
                      "zero weights produced a non-finite center");
        close_to(cz.x, 0.0, "zero weights produced a non-zero center");

        // an empty 2D set as well
        PrincipalAxes<2> empty2d;
        empty2d.begin();
        empty2d.end();
        test::require(std::isfinite(empty2d.center<double>().x), "an empty 2D set produced a non-finite center");
    }

    // coincident points have no spread, and their eigenvalues are never negative
    {
        PrincipalAxes<3> pca;
        pca.begin();
        for (int i = 0; i < 10; ++i)
            pca.add(dvec3(5, 5, 5));
        pca.end();
        close_to(pca.center<double>().x, 5.0, "the center of coincident points is wrong");
        for (int i = 0; i < 3; ++i) {
            test::require(pca.eigen_value(i) >= 0.0, "a degenerate set reported a negative eigenvalue");
            test::require(pca.eigen_value(i) < 1e-12, "coincident points have a non-zero eigenvalue");
        }
    }

    // beyond three dimensions: 4D uses the solver's own 4x4 path, 5D the generic one. Points at +-(i+1)
    // on each axis have eigenvalues (i+1)^2 / N.
    {
        const double expected4[4] = {4.0, 2.25, 1.0, 0.25};
        PrincipalAxes<4> pca4;
        pca4.begin();
        for (int axis = 0; axis < 4; ++axis) {
            for (double sign : {-1.0, 1.0}) {
                Vec<4, double> p(0.0);
                p[axis] = sign * double(axis + 1);
                pca4.add(p);
            }
        }
        pca4.end();
        test::require(length(pca4.center<double>()) < 1e-12, "the 4D center is not at the origin");
        for (int i = 0; i < 4; ++i) {
            close_to(pca4.eigen_value(i), expected4[i], "the 4D eigenvalues are wrong");
            const Vec<4, double> axis = pca4.axis<double>(i);
            close_to(length(axis), 1.0, "a 4D axis is not normalized");
            for (int c = 0; c < 4; ++c)
                close_to(std::abs(axis[c]), c == 3 - i ? 1.0 : 0.0,
                         "a 4D axis does not follow the expected coordinate");
        }

        const double expected5[5] = {5.0, 3.2, 1.8, 0.8, 0.2};
        PrincipalAxes<5> pca5;
        pca5.begin();
        for (int axis = 0; axis < 5; ++axis) {
            for (double sign : {-1.0, 1.0}) {
                Vec<5, double> p(0.0);
                p[axis] = sign * double(axis + 1);
                pca5.add(p);
            }
        }
        pca5.end();
        test::require(length(pca5.center<double>()) < 1e-12, "the 5D center is not at the origin");
        for (int i = 0; i < 5; ++i) {
            close_to(pca5.eigen_value(i), expected5[i], "the 5D eigenvalues are wrong");
            const Vec<5, double> axis = pca5.axis<double>(i);
            close_to(length(axis), 1.0, "a 5D axis is not normalized");
            for (int c = 0; c < 5; ++c)
                close_to(std::abs(axis[c]), c == 4 - i ? 1.0 : 0.0,
                         "a 5D axis does not follow the expected coordinate");
        }
    }

    // 4D and 5D sets that are not axis-aligned: their covariance matrices are dense, so the axes have to
    // come from the solver instead of the diagonal
    check_rotated_covariance<4>();
    check_rotated_covariance<5>();

    // the float instantiation agrees with the double one
    {
        const std::vector<dvec3> points{{0, 0, 0}, {4, 0, 0}, {0, 3, 0}, {0, 0, 2}};
        PrincipalAxes<3, double> double_pca;
        double_pca.begin();
        double_pca.add(points.begin(), points.end());
        double_pca.end();
        PrincipalAxes<3, float> float_pca;
        float_pca.begin();
        for (const auto &p : points)
            float_pca.add(vec3(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)));
        float_pca.end();
        test::require(std::abs(double_pca.eigen_value(0) - float_pca.eigen_value(0)) < 1e-5,
                      "the float instantiation disagrees with the double one");
        test::require(std::abs(dot(double_pca.axis<double>(0), dvec3(float_pca.axis<float>(0)))) > 1.0 - 1e-5,
                      "the float instantiation disagrees with the double one");
    }
}); }

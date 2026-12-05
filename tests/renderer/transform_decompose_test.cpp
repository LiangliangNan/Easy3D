// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/renderer/transform_decompose.h>
#include <easy3d/core/quat.h>
#include <cmath>
using namespace easy3d;

namespace {
    const float tolerance = 1e-4f;

    void close_to(float actual, float expected, const char *message) {
        test::require(std::abs(actual - expected) <= tolerance, message);
    }

    void close_to(const vec3 &actual, const vec3 &expected, const char *message) {
        for (int i = 0; i < 3; ++i)
            close_to(actual[i], expected[i], message);
    }

    void close_to(const vec4 &actual, const vec4 &expected, const char *message) {
        for (int i = 0; i < 4; ++i)
            close_to(actual[i], expected[i], message);
    }

    void close_to(const mat3 &actual, const mat3 &expected, const char *message) {
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                close_to(actual(i, j), expected(i, j), message);
    }

    void close_to(const mat4 &actual, const mat4 &expected, const char *message) {
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                close_to(actual(i, j), expected(i, j), message);
    }

    // the columns of a linear map scaled by s (i.e., A * diag(s))
    mat3 scaled(const mat3 &A, const vec3 &s) {
        return mat3(A.col(0) * s.x, A.col(1) * s.y, A.col(2) * s.z);
    }

    mat4 affine(const mat3 &A, const vec3 &t) {
        mat4 M = mat4(A);
        M(0, 3) = t.x;
        M(1, 3) = t.y;
        M(2, 3) = t.z;
        return M;
    }

    mat4 scaled_down(const mat4 &M, float w) {
        mat4 result;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                result(i, j) = M(i, j) / w;
        return result;
    }
}

int main() { return test::run("decomposition of translation, rotation, scale, skew and perspective",[] {
    const vec3 translation(10.0f, -20.0f, 30.0f);
    const vec3 scaling(2.0f, 3.0f, 4.0f);
    const mat3 rotation = mat3::rotation(normalize(vec3(0.3f, 0.5f, 0.8f)), 0.7f);
    const mat4 M = affine(scaled(rotation, scaling), translation);

    // scaling, rotation and translation
    vec3 ds;
    mat3 dR;
    vec3 dt;
    transform::decompose(M, ds, dR, dt);
    close_to(ds, scaling, "scaling was not recovered");
    close_to(dt, translation, "translation was not recovered");
    close_to(dR, rotation, "rotation was not recovered");

    // the same, without scaling
    mat3 dR2;
    vec3 dt2;
    transform::decompose(affine(rotation, translation), dR2, dt2);
    close_to(dR2, rotation, "a rotation without scaling was not recovered");
    close_to(dt2, translation, "a translation without scaling was not recovered");

    // a mirror is reported as a negative scaling on every axis; the product still reproduces the input
    const vec3 mirror(-2.0f, 3.0f, 4.0f);
    vec3 ms;
    mat3 mR;
    vec3 mt;
    transform::decompose(affine(scaled(rotation, mirror), translation), ms, mR, mt);
    close_to(scaled(mR, ms), scaled(rotation, mirror), "a mirrored transform was not reproduced");

    // translation, rotation and scaling, with no skew and no perspective
    vec3 gs, gt, skew;
    quat q;
    vec4 perspective;
    test::require(transform::decompose(M, gs, q, gt, skew, perspective), "a rigid transform was rejected");
    close_to(gs, scaling, "the general decomposition lost the scaling");
    close_to(gt, translation, "the general decomposition lost the translation");
    close_to(skew, vec3(0.0f, 0.0f, 0.0f), "an unskewed transform reported a skew");
    close_to(perspective, vec4(0.0f, 0.0f, 0.0f, 1.0f), "an affine transform reported a perspective");
    close_to(mat3(q), rotation, "the extracted quaternion does not rotate like the input");
    close_to(mat4(gs, q, gt), M, "the transform was not reconstructed");

    // a sheared linear map: the scale is the orthogonal one and the shears are (yz, xz, xy)
    const mat3 sheared(2.0f, 0.5f, 0.3f,
                       0.0f, 3.0f, 0.4f,
                       0.0f, 0.0f, 4.0f);
    vec3 us, ut, uk;
    quat uq;
    vec4 up;
    test::require(transform::decompose(affine(rotation * sheared, translation), us, uq, ut, uk, up),
                  "a sheared transform was rejected");
    close_to(us, scaling, "the sheared decomposition lost the scaling");
    close_to(uk, vec3(0.1f, 0.075f, 1.0f / 6.0f), "the shear factors were not recovered");
    const mat3 uR = mat3(uq);
    close_to(mat3(uR.col(0) * us.x,
                  (uR.col(1) + uR.col(0) * uk.z) * us.y,
                  (uR.col(2) + uR.col(1) * uk.x + uR.col(0) * uk.y) * us.z),
             rotation * sheared, "the sheared transform was not reconstructed");

    // perspective: the fourth row is reported as a vector and the rest is unchanged
    mat4 persp = mat4::identity();
    persp(3, 0) = 0.1f;
    persp(3, 1) = -0.2f;
    persp(3, 2) = 0.05f;
    const mat4 Mp = persp * M;
    vec3 ps, pt, pk;
    quat pq;
    vec4 pp;
    test::require(transform::decompose(Mp, ps, pq, pt, pk, pp), "a perspective transform was rejected");
    // the outputs describe M normalized by M(3, 3), so the three scale/shear/translation components are
    // scaled down and the perspective's w component carries the same factor
    const float w = Mp(3, 3);
    close_to(pp, vec4(0.1f, -0.2f, 0.05f, 1.0f / w), "the perspective row was not recovered");
    close_to(ps, scaling * (1.0f / w), "the perspective decomposition lost the scaling");
    close_to(pt, translation * (1.0f / w), "the perspective decomposition lost the translation");
    const mat3 pr = mat3(pq);
    mat4 recombine = mat4::identity();
    for (int i = 0; i < 4; ++i)
        recombine(3, i) = pp[i];
    close_to(recombine * affine(mat3(pr.col(0) * ps.x, pr.col(1) * ps.y, pr.col(2) * ps.z), pt),
             scaled_down(Mp, w), "the perspective transform was not reconstructed");

    // inputs the decomposition cannot express are rejected instead of producing garbage
    vec3 bs, bt, bskew;
    quat bq;
    vec4 bp;
    mat4 zero = mat4::identity();
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            zero(i, j) = 0.0f;
    test::require(!transform::decompose(zero, bs, bq, bt, bskew, bp), "a zero matrix was accepted");
    test::require(!transform::decompose(affine(scaled(rotation, vec3(2.0f, 3.0f, 0.0f)), translation),
                                        bs, bq, bt, bskew, bp),
                  "a singular transform was accepted");
}); }

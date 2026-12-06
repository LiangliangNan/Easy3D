// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/core/curve.h>
#include <easy3d/core/mat.h>
#include <easy3d/core/matrix.h>
#include <easy3d/core/matrix_algo.h>
#include <cmath>
#include <sstream>

using namespace easy3d;

int main() { return test::run("mat/matrix arithmetic, factorisation and singular inputs",[] {
    // --- mat3 from mat2: the source is the upper-left block, the remaining entries are identity
    mat2 m2;
    m2(0,0)=1; m2(0,1)=2; m2(1,0)=3; m2(1,1)=4;
    mat3 m3(m2);
    test::require(m3(0,0)==1 && m3(0,1)==2 && m3(1,0)==3 && m3(1,1)==4,"mat3(mat2) lost the source entries");
    test::require(m3(0,2)==0 && m3(1,2)==0 && m3(2,0)==0 && m3(2,1)==0 && m3(2,2)==1,
                  "mat3(mat2) must pad with the identity");

    // --- determinant of a singular matrix is zero (the LU decomposition fails)
    mat3 singular = mat3::identity();
    singular(0,0)=1; singular(0,1)=2; singular(0,2)=3;
    singular(1,0)=2; singular(1,1)=4; singular(1,2)=6;   // row 1 = 2 * row 0
    test::require(std::abs(determinant(singular))<1e-6f,"a singular matrix must have a zero determinant");
    test::require(std::abs(determinant(mat3::identity())-1.f)<1e-6f,"det(identity) must be 1");

    // --- solving with a singular matrix must fail instead of using uninitialized pivot indices
    mat3 zero = mat3::identity();
    zero *= 0.f;
    Mat<3,2,float> system_rhs;
    system_rhs(0,0) = 1;
    mat3 coefficient_inverse;
    Mat<3,2,float> solution;
    test::require(!gauss_jordan_elimination(zero, system_rhs, &coefficient_inverse, &solution),
                  "solving a singular system must report failure");

    // --- the generic inverse agrees with the specialised small-matrix inverses
    mat3 invertible = mat3::identity();
    invertible(0,1) = 2; invertible(0,2) = 0;
    invertible(1,0) = 0; invertible(1,1) = 1; invertible(1,2) = 1;
    invertible(2,0) = 1; invertible(2,1) = 0; invertible(2,2) = 2;
    mat3 product = invertible * inverse(invertible);
    test::require(std::abs(product(0,0)-1.f)<1e-5f && std::abs(product(0,1))<1e-5f &&
                  std::abs(product(1,2))<1e-5f && std::abs(product(2,2)-1.f)<1e-5f,
                  "a matrix times its inverse must be the identity");

    // --- a zero rotation vector is the identity, not 0/0
    mat3 no_rotation = mat3::rotation(vec3(0,0,0));
    test::require(no_rotation(0,0)==1 && no_rotation(1,1)==1 && no_rotation(2,2)==1 && no_rotation(0,1)==0,
                  "mat3::rotation(zero) must be the identity");
    mat4 no_rotation4 = mat4::rotation(vec3(0,0,0));
    test::require(no_rotation4(0,0)==1 && no_rotation4(3,3)==1,"mat4::rotation(zero) must be the identity");
    mat3 quarter_turn = mat3::rotation(vec3(0,0,1), 1.5707963267948966f);
    vec3 rotated = quarter_turn * vec3(1,0,0);
    test::require(std::abs(rotated.x)<1e-6f && std::abs(rotated.y-1.f)<1e-6f,"a quarter turn about z must map x to y");

    // --- elementwise matrix operations (these did not compile before)
    Matrix<double> lhs(2,2), rhs(2,2);
    lhs(0,0)=2; lhs(0,1)=4; lhs(1,0)=6; lhs(1,1)=8;
    rhs(0,0)=3; rhs(0,1)=5; rhs(1,0)=7; rhs(1,1)=9;
    test::require(elem_mult(lhs,rhs)(0,0)==6 && elem_mult(lhs,rhs)(1,1)==72,"elem_mult differs");
    test::require(std::abs(elem_divd(lhs,rhs)(0,0)-2.0/3.0)<1e-15,"elem_divd differs");
    Matrix<double> inplace = lhs;
    elem_mult_eq(inplace,rhs);
    test::require(inplace(1,0)==42,"elem_mult_eq differs");

    // --- vector stream input validates its size
    std::istringstream good("3 1.5 2.5 3.5");
    std::vector<double> values;
    good >> values;
    test::require(values.size()==3 && values[2]==3.5,"vector input must read its size and elements");
    std::istringstream bad("-2");
    std::vector<double> rejected;
    bad >> rejected;
    test::require(bad.fail() && rejected.empty(),"a negative size must be rejected without resizing");

    // --- SVD resizes its outputs and reconstructs the input
    MATRIX A(3,2);
    A(0,0)=1; A(0,1)=0;
    A(1,0)=0; A(1,1)=2;
    A(2,0)=3; A(2,1)=0;
    MATRIX U, S, V;
    svd_decompose(A,U,S,V);
    test::require(U.rows()==3 && U.cols()==3 && S.rows()==3 && S.cols()==2 && V.rows()==2 && V.cols()==2,
                  "the svd output dimensions differ");
    double error = 0;
    for (int i=0; i<3; ++i) {
        for (int j=0; j<2; ++j) {
            double value = 0;
            for (int k=0; k<3; ++k)
                for (int l=0; l<2; ++l)
                    value += U(i,k)*S(k,l)*V(j,l);
            error = std::max(error, std::abs(value-A(i,j)));
        }
    }
    test::require(error<1e-9,"the svd must reconstruct the input matrix");

    // --- the inverse of a non-square matrix is reported as an empty matrix
    test::require(inverse(MATRIX(2,3)).rows()==0,"the inverse of a non-square matrix must be empty");

    // --- curve sampling with include_end must not duplicate the endpoint (t = 1 is already sampled)
    {
        std::vector<vec2> points;
        curve::quadratic(vec2(0,0), vec2(0.5f,1), vec2(1,0), points, 4, true);
        test::require(points.size() == 5, "include_end must not append a duplicate endpoint (quadratic)");
        test::require(points.back() == vec2(1,0), "include_end must end exactly at the endpoint (quadratic)");

        std::vector<vec3> points3;
        curve::cubic(vec3(0,0,0), vec3(0,1,0), vec3(1,1,0), vec3(1,0,0), points3, 4, true);
        test::require(points3.size() == 5, "include_end must not append a duplicate endpoint (cubic)");
        test::require(points3.back() == vec3(1,0,0), "include_end must end exactly at the endpoint (cubic)");
    }
}); }

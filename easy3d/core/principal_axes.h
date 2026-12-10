/** \cond LICENSE
 * Copyright (C) 2015-present by Liangliang Nan <liangliang.nan@gmail.com>
 * Copyright (C) 2000-2005 INRIA - Project ALICE
 *
 * The code in this file is partly from OGF/Graphite (2.0 alpha-4) with
 * modifications and enhancement:
 *      https://gforge.inria.fr/forum/forum.php?forum_id=11459
 * The original code was distributed under the GNU GPL license.
 \endcond */


#ifndef EASY3D_CORE_PRINCIPAL_AXES_H
#define EASY3D_CORE_PRINCIPAL_AXES_H

#include <easy3d/core/types.h>


namespace easy3d {

    /**
     * \brief Computes the principal axes for a set of points in two or more dimensions.
     * \tparam DIM The spatial dimension (at least 2; 1D is degenerate and not supported).
     * \tparam FT The floating-point type used for computations (float or double). Defaults to 'double'.
     * \note Using 'float' may lead to significant numerical errors, especially when processing a large
     *       number of points with varying coordinate scales, due to floating-point precision limitations.
     * \note Point weights are expected to be non-negative. With fewer than DIM + 1 contributing points
     *       (or a zero total weight) the result is the standard basis with eigenvalues 1, since the
     *       principal directions are not defined by the data.
     * \note Dimensions 2, 3 and 4 use the eigen solver's dedicated tridiagonal reductions; higher
     *       dimensions use its generic O(DIM ^ 3) reduction and are slower.
     * \class PrincipalAxes easy3d/core/principal_axes.h
     */
    template <int DIM, typename FT = double>
    class PrincipalAxes {
        // DIM = 1 is rejected: a single principal direction is always +-1, and EigenSolver requires 2x2 or larger.
        static_assert(DIM >= 2, "PrincipalAxes needs at least 2 spatial dimensions");

    public:
        /**
         * \brief Default constructor.
         */
        PrincipalAxes();
        /**
         * \brief Destructor.
         */
        ~PrincipalAxes() = default;

        /**
         * \brief Begins adding points.
         * \details Resets the accumulated statistics, so a new set of points can be processed. Until end()
         *      is called, the axes are the standard basis with eigenvalues 1.
         */
        void begin();

        /**
         * \brief Adds a point \p p with a \p weight.
         * \details This function supports different types of vectors, e.g. vec3, dvec3, and ivec3.
         * \tparam FT2 The type of the point's coordinates.
         * \param p The point to be added.
         * \param weight The weight of the point (must be non-negative, default is 1).
         */
        template<typename FT2>
        void add(const Vec<DIM, FT2>& p, FT2 weight = FT2(1));

        /**
         * \brief Ends adding points.
         * \details Computes the center, the eigenvalues (descending) and the corresponding axes. When the
         *      data cannot define the axes (fewer than DIM + 1 contributing points, or a zero total weight)
         *      the standard basis is reported and the eigenvalues are 1; the center is still the (weighted)
         *      average when at least one point contributed, and the origin otherwise.
         */
        void end();

        /**
         * \brief Adds a set of points (internally it iteratively calls add()).
         * \tparam InputIterator The type of the input iterator.
         * \param first The beginning of the range of points.
         * \param last The end of the range of points.
         */
        template <typename InputIterator>
        void add(InputIterator first, InputIterator last);

        /**
         * \brief The weighted average of the points.
         * \details This function supports different types of vectors, e.g. vec3, dvec3. To call this function, use
         *      \code
         *          center = pca.center<float>();
         *      \endcode
         * \tparam FT2 The type of the floating-point number for the result.
         * \return The center of the points.
         */
        template<typename FT2>
        Vec<DIM, FT2> center() const;

        /**
         * \brief The \p i_th axis.
         * \details This function supports different types of vectors, e.g. vec3 and dvec3. To call this function, use
         *      \code
         *          normal = pca.axis<float>(2);
         *      \endcode
         * \tparam FT2 The type of the floating-point number for the result.
         * \param i The index of the axis.
         * \return The \p i_th axis.
         * \note The eigenvectors are sorted according to the eigenvalues, which are stored in descending order.
         */
        template<typename FT2>
        Vec<DIM, FT2> axis(int i) const;

        /**
         * \brief The \p i_th eigenvalue.
         * \param i The index of the eigenvalue.
         * \return The \p i_th eigenvalue.
         * \note The eigenvalues are sorted in descending order. They are the eigenvalues of the covariance
         *       matrix, hence non-negative: round-off below zero is reported as 0.
         */
        FT eigen_value(int i) const;

    private:
        /// Reports the standard basis with eigenvalues 1 (used when the data cannot define the axes).
        void set_trivial_basis();

        FT	center_[DIM];
        FT	axis_[DIM][DIM];
        FT	eigen_value_[DIM];

        Mat<DIM, DIM, double> M_;
        int  nb_points_;
        FT   sum_weights_;
    } ;

} // namespace easy3d


#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <easy3d/core/eigen_solver.h>


namespace easy3d {


    template <int DIM, typename FT>
	PrincipalAxes<DIM, FT>::PrincipalAxes() : nb_points_(0), sum_weights_(0) {
		for (int i = 0; i < DIM; ++i) {
			center_[i] = 0;
            for (int j = 0; j < DIM; ++j)
				M_(i, j) = 0;
		}
        // Never report an all-zero axis, not even before any point is added.
        set_trivial_basis();
    }


    template <int DIM, typename FT>
    template <typename FT2>
    Vec<DIM, FT2> PrincipalAxes<DIM, FT>::center() const {
        return Vec<DIM, FT2>(center_) ;
    }


    template <int DIM, typename FT>
    template <typename FT2>
    Vec<DIM, FT2> PrincipalAxes<DIM, FT>::axis(int i) const {
        assert(i >= 0 && i < DIM) ;
        return Vec<DIM, FT2>(axis_[i]) ;
    }


    template <int DIM, typename FT>
    FT PrincipalAxes<DIM, FT>::eigen_value(int i) const {
        assert(i >= 0 && i < DIM) ;
        return eigen_value_[i] ;
    }


    template <int DIM, typename FT>
    void PrincipalAxes<DIM, FT>::begin() {
        nb_points_ = 0 ;
        sum_weights_ = 0 ;
        for (int i = 0; i < DIM; ++i) {
            center_[i] = 0;
            for (int j = 0; j < DIM; ++j)
                M_(i, j) = 0;
        }
        set_trivial_basis();
    }


    template <int DIM, typename FT>
    void PrincipalAxes<DIM, FT>::set_trivial_basis() {
        for (int i = 0; i < DIM; ++i) {
            eigen_value_[i] = FT(1);
            for (int j = 0; j < DIM; ++j)
                axis_[i][j] = (i == j ? FT(1) : FT(0));
        }
    }


    template <int DIM, typename FT>
    void PrincipalAxes<DIM, FT>::end() {
        // Nothing contributed (no point, or only zero weights): the center is not a ratio of the total
        // weight, so normalizing it would divide by zero.
        if (sum_weights_ <= FT(0)) {
            for (int i = 0; i < DIM; ++i)
                center_[i] = FT(0);
            set_trivial_basis();
            return;
        }

        for (int i = 0; i < DIM; ++i)
            center_[i] /= sum_weights_;

        // If the system is under-determined, return the trivial basis.
        if (nb_points_ < DIM + 1) {
            set_trivial_basis();
        }
        else {
            for (int i = 0; i < DIM; ++i) {
                for (int j = i; j < DIM; ++j) {
                    M_(i, j) = M_(i, j)/sum_weights_ - center_[i]*center_[j];
                    if (i != j)
                        M_(j, i) = M_(i, j);
                }

                if( M_(i, i) <= FT(0))
                    M_(i, i) = std::numeric_limits<FT>::min();
            }

            EigenSolver< Mat<DIM, DIM, double> > solver(DIM);
            solver.solve(M_, EigenSolver<Mat<DIM, DIM, double> >::DECREASING);

            for (int i=0; i<DIM; ++i) {
                // A covariance matrix is positive semi-definite; tiny negative values are round-off.
                eigen_value_[i] = std::max(FT(0), static_cast<FT>(solver.eigen_value(i)));
                for (int j=0; j<DIM; ++j)
                    axis_[i][j] = static_cast<FT>(solver.eigen_vector(j, i)); // eigenvectors are stored in columns
            }

            // Normalize the eigen vectors
            for(int i=0; i<DIM; i++) {
                FT sqr_len(0);
                for(int j=0; j<DIM; j++)
                    sqr_len += (axis_[i][j] * axis_[i][j]);
                FT s = std::sqrt(sqr_len);
                s = (s > std::numeric_limits<FT>::min()) ? FT(1) / s : FT(0);
                for (int j = 0; j < DIM; ++j)
                    axis_[i][j] *= s;
            }
        }
    }


    // The covariance matrix:
    // If A and B have components a_i and b_j respectively, then
    // the covariance matrix C has a_i*b_j as its ij-th entry.
    template <int DIM, typename FT>
    template <typename FT2>
    void PrincipalAxes<DIM, FT>::add(const Vec<DIM, FT2>& p, FT2 weight) {
        for (int i = 0; i < DIM; ++i) {
            center_[i] += p[i] * weight ;
            for (int j = i; j < DIM; ++j)
                M_(i, j) += weight * p[i] * p[j];
        }
        nb_points_++ ;
        sum_weights_ += weight ;
    }


    // add a set of point (it internally calls add())
    template <int DIM, typename FT>
    template <typename InputIterator >
    void PrincipalAxes<DIM, FT>::add(InputIterator first, InputIterator last) {
        assert(first != last);
        for (InputIterator it = first; it != last; ++it) {
            add(*it);
        }
    }

} // namespace easy3d

#endif  // EASY3D_CORE_PRINCIPAL_AXES_H


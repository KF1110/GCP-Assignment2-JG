#include <cstring>
#include <chrono>
#include <cmath>
#include <cassert>
#include "sdl3-uws/sdl3-print.hpp"    // std::print, std::println
#include <immintrin.h>
#include "stats.hpp"

struct mat
{
  // n.b. this call to new has no alignment specification
  mat(const size_t sz) : data_{new float[sz*sz]}, sz_{sz} {}  // constructor
  ~mat() { delete [] data_; }                                 // destructor

        float& operator[](const std::size_t i)       { return data_[i]; }
  const float& operator[](const std::size_t i) const { return data_[i]; }

  bool operator==(const mat &rhs) const
  {
    bool b = true;
    const float tolerance = 0.1f;

    for (int i = 0; i < sz_; i++) {
      for (int j = 0; j < sz_; j++) {
        const float diff = std::abs((*this)[i*sz_+j] - rhs[i*sz_+j]);
        b = b && (diff < tolerance);
      }
    }

    return b;
  }

  float *data_;
  const size_t sz_;
};

struct mat_d
{
    // n.b. this call to new has no alignment specification
    mat_d(const size_t sz) : data_{ new double[sz * sz] }, sz_{ sz } {}  // constructor
    ~mat_d() { delete[] data_; }                                 // destructor

    double& operator[](const std::size_t i) { return data_[i]; }
    const double& operator[](const std::size_t i) const { return data_[i]; }

    bool operator==(const mat& rhs) const
    {
        bool b = true;
        const float tolerance = 0.1f;

        for (int i = 0; i < sz_; i++) {
            for (int j = 0; j < sz_; j++) {
                const float diff = std::abs((*this)[i * sz_ + j] - rhs[i * sz_ + j]);
                b = b && (diff < tolerance);
            }
        }

        return b;
    }

    double* data_;
    const size_t sz_;
};


void matmul(mat &mres, const mat &m1, const mat &m2)
{
  for (int i = 0; i < mres.sz_; i++)
  {
    for (int j = 0; j < mres.sz_; j++)
    {
      mres[i*mres.sz_+j] = 0;
      for (int k = 0; k < mres.sz_; k++)
      {
        mres[i*mres.sz_+j] += m1[i*mres.sz_+k] * m2[k*mres.sz_+j];
      }
    }
  }
}



void matmul_single_tread(mat& mres, const mat& m1, const mat& m2, int startRow, int endRow)
{
    for (int i = startRow; i < endRow; i++)
    {
        for (int j = 0; j < mres.sz_; j++)
        {
            mres[i * mres.sz_ + j] = 0;
            for (int k = 0; k < mres.sz_; k++)
            {
                mres[i * mres.sz_ + j] += m1[i * mres.sz_ + k] * m2[k * mres.sz_ + j];
            }
        }
    }
}

void matmul_multithreading(mat& mres, const mat& m1, const mat& m2, const unsigned int num_threads)
{
    // this is the number of threads that will process the matrix multiplication
    //const int num_threads = 4;

    // This is the chunk that the individual thread processes.
    int size = mres.sz_ / num_threads;
    std::vector<std::thread> t(num_threads);;

    for (int i = 0; i < num_threads; i++)
    {
        t[i] = std::thread{ matmul_single_tread, std::ref(mres), std::ref(m1) ,std::ref(m2), size * i, size * i + size };
    }

    for (int i = 0; i < num_threads; i++)
    {
        t[i].join();
    }
}


void matmul_simd(mat& mres, const mat& m1, const mat& m2)
{
    __m128 simd_m1, simd_m2, simd_mres;

    // This loops once for each row
    for (int i = 0; i < mres.sz_; i++)
    {
        // This loops for each column, assuming the matrix is equally as wide as it is long.
        for (int j = 0; j < mres.sz_; j++)
        {
            // set the SIMD lane to zero.
            simd_mres = _mm_set1_ps(0);

            for (int k = 0; k < mres.sz_; k += 4)
            {

                simd_m1 = _mm_loadu_ps(&m1[i * mres.sz_ + k]);
                simd_m2 = _mm_set_ps(m2[(k + 3) * mres.sz_ + j], m2[(k + 2) * mres.sz_ + j], m2[(k + 1) * mres.sz_ + j], m2[k * mres.sz_ + j]);

                // in the first cycle of the loop, we are multiplying the first four numbers of the row; ex 1, 2, 3, 4
                // by the first four numbers of the column; ex 1, 9, 17, 25
                // the above lines load the values into the SIMD lanes.

                // on our first cycle around the loop, simd_mres = 0, 0, 0, 0. All lanes are empty
                // this line is effectively, {0,0,0,0} + {1*1,2*9,3*17,4*25}. This makes simd_mres = {2,18,51,100}
                // in the following loop, this function then becomes, {2,18,51,100} + {5*33,6*41,7*49,8*57} = {166,264,394,556}
                simd_mres = _mm_add_ps(simd_mres, _mm_mul_ps(simd_m1, simd_m2));
            }

            // we store the four numbers in the SIMD lanes into a float
            float tmp[4];
            _mm_store_ps(&tmp[0], simd_mres);

            // we then add the four values in the SIMD lanes together to get the final value of the first number in the Matrix after multiplication.
            // in the 8x8 example, this is {166 + 264 + 394 + 556} = 1380
            mres[i * mres.sz_ + j] = tmp[0] + tmp[1] + tmp[2] + tmp[3];

        }
    }
}

void matmul_simd_double(mat_d& mres, const mat_d& m1, const mat_d& m2)
{
    __m128d simd_m1, simd_m2, simd_mres;

    for (int i = 0; i < mres.sz_; i++)
    {
        for (int j = 0; j < mres.sz_; j++)
        {
            simd_mres = _mm_set1_pd(0);

            for (int k = 0; k < mres.sz_; k += 2)
            {
                simd_m1 = _mm_loadu_pd(&m1[i * mres.sz_ + k]);

                simd_m2 = _mm_set_pd(m2[(k + 1) * mres.sz_ + j], m2[k * mres.sz_ + j]);

                simd_mres = _mm_add_pd(simd_mres, _mm_mul_pd(simd_m1, simd_m2));
            }

            double tmp[2];
            _mm_store_pd(&tmp[0], simd_mres);

            mres[i * mres.sz_ + j] = tmp[0] + tmp[1];

        }
    }
}

void print_mat(const mat &m)
{
  for (int i = 0; i < m.sz_; i++)
  {
    for (int j = 0; j < m.sz_; j++)
    {
      std::print("{:3} ", m[i*m.sz_+j]);
    }
    std::println();
  }
  std::println();
}

void print_mat(const mat_d& m)
{
    for (int i = 0; i < m.sz_; i++)
    {
        for (int j = 0; j < m.sz_; j++)
        {
            std::print("{:3} ", m[i * m.sz_ + j]);
        }
        std::println();
    }
    std::println();
}

// A simple initialisation pattern. For an 8x8 matrix:

//  1   2   3   4   5   6   7   8
//  9  10  11  12  13  14  15  16
// 17  18  19  20  21  22  23  24
// 25  26  27  28  29  30  31  32
// 33  34  35  36  37  38  39  40
// 41  42  43  44  45  46  47  48
// 49  50  51  52  53  54  55  56
// 57  58  59  60  61  62  63  64

void init_mat(mat &m)
{
  int count = 1;
  for (int i = 0; i < m.sz_; i++)
  {
    for (int j = 0; j < m.sz_; j++)
    {
      m[i*m.sz_+j] = count++;
    }
  }
}

void init_mat_d(mat_d& m)
{
    int count = 1;
    for (int i = 0; i < m.sz_; i++)
    {
        for (int j = 0; j < m.sz_; j++)
        {
            m[i * m.sz_ + j] = count++;
        }
    }
}

int main(int argc, char *argv[])
{

    unsigned int matrixSize = 6;

    for (unsigned int i = 0; i <= 3; i++)
    {
        unsigned int SZ = 1 << matrixSize; // (1 << 10) == 1024
        mat mres{ SZ }, m{ SZ }, id{ SZ }, mres_simd{ SZ }, mres_multithreading{ SZ };
        mat_d mres_d{ SZ }, m_d{ SZ }, id_d{ SZ }, mres_simd_d{ SZ };

        std::println("Each {}x{} matrix is {} bytes.", SZ, SZ, sizeof(float) * SZ * SZ);

        init_mat(m);
        init_mat_d(m_d);


        using namespace std::chrono;
        time_point<high_resolution_clock> t1, t2;

        ////////////////////////////////////////////////////////////////

        //print_mat(m);
        //print_mat(m);

        t1 = high_resolution_clock::now();
        matmul(mres, m, m);

        t2 = high_resolution_clock::now();

        //print_mat(mres);

        double d = duration<double, std::milli>(t2 - t1).count();
        std::println("{:f} milliseconds.", d);

        ////////////////////////////////////////////////////////////////

        t1 = high_resolution_clock::now();
        matmul_simd(mres_simd, m, m);
        t2 = high_resolution_clock::now();

        //print_mat(mres_simd);

        d = duration<double, std::milli>(t2 - t1).count();
        std::println("{:f} milliseconds.", d);

        ////////////////////////////////////////////////////////////////

        t1 = high_resolution_clock::now();
        matmul_simd_double(mres_simd_d, m_d, m_d);
        t2 = high_resolution_clock::now();

        //print_mat(mres_simd_d);

        d = duration<double, std::milli>(t2 - t1).count();
        std::println("{:f} milliseconds.", d);

        ////////////////////////////////////////////////////////////////

        for (unsigned num_threads = 1; num_threads <= 8;)
        {

            std::vector<double> time;
            for (int i = 0; i < 6; i++)
            {
                t1 = high_resolution_clock::now();
                matmul_multithreading(mres_multithreading, m, m, num_threads);

                t2 = high_resolution_clock::now();

                d = duration<double, std::milli>(t2 - t1).count();
                std::println(" The ammount of threads is {}", num_threads);
                std::println(" {:f} milliseconds.", d);

                time.push_back(d);

            }
            std::println("Mean time = {:f} milliseconds", average(time));
            std::println("Standard deviation = {:f} milliseconds", sample_standard_deviation(time));
            num_threads = num_threads * 2;
        }

        ///////////////////////////////////////////////////////////////

        matrixSize++;

        const bool correct = mres_multithreading == mres;

        assert(correct); // uncomment when you have implemented matmul_simd
        if (!correct)
        {
            return -1;
        }
    }
    return 0;
}

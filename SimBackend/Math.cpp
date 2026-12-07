#include "Math.h"
#include <stdexcept>
#include <set>
#include <vector> 

namespace Math {
	void newtonIteration(int n, double *x, double **m) {
		bool atConvergence = true;

		gaussianElimination(n, m);
		double *delta = new double[n];
		// Back substitution: see report section 2.4.1.5
		for (int i = n - 1; i >= 0; i--) {
			double sum = m[i][n];
			for (int j = i + 1; j < n; j++) {
				sum -= delta[j] * m[i][j];
			}
			delta[i] = sum / m[i][i];
		}

		// The size check ensures it safely resets if you load a new circuit with more/less nodes.
		static std::vector<double> lastDelta;
		if (lastDelta.size() != n) {
			lastDelta.assign(n, 0.0);
		}

		for (int i = 0; i < n; i++) {
			double step = delta[i];
			double limit = 0.3; 
          
			if (step * lastDelta[i] < 0.0) {
				limit = 0.02; 
			}

			if (step > limit) step = limit;
			if (step < -limit) step = -limit;
          
			x[i] += step;
          
			// Save this step for the next iteration's bounce check
			lastDelta[i] = step; 
		}
		delete[] delta;
	}
	
	//See report section 2.4.1.4
	void gaussianElimination(int n, double **m) {
		std::vector<int> pivotNonZeroCols;
		pivotNonZeroCols.reserve(n + 1);

		for (int r = 0; r < n; r++) {
			int i_max = argmax2<int, double>([&](int x) -> double { return std::abs(m[x][r]); }, r, n - 1, 1);
			if (m[i_max][r] == 0)
				throw new std::runtime_error("Matrix is singular");

			// Swap rows
			double *tmpRow = m[r];
			m[r] = m[i_max];
			m[i_max] = tmpRow;

			const double pivot = m[r][r];
			const double *pivotRow = m[r];

			// Collect the nonzero columns once for all affected rows.
			pivotNonZeroCols.clear();
			for (int j = r + 1; j < n + 1; j++) {
				if (pivotRow[j] != 0.0) {
					pivotNonZeroCols.push_back(j);
				}
			}

			for (int i = r + 1; i < n; i++) {
				double *row = m[i];
				if (row[r] != 0.0) {
					const double factor = row[r] / pivot;
					for (int j : pivotNonZeroCols) {
						row[j] -= pivotRow[j] * factor;
					}
					row[r] = 0.0;
				}
			}
		}
	}



	double exp_safe(double x, double limit) {
		if (x > limit) {
			return exp(limit)*(x - limit + 1);
		}
		else if (x < -limit) {
			return exp(-limit)*(x + limit + 1);
		}
		else {
			return exp(x);
		}
	}

	double exp_deriv(double x, double limit) {
		double val;
        
		if (x > limit) {
			val = exp(limit);
		}
		else if (x < -limit) {
			val = exp(-limit);
		}
		else {
			val = exp(x);
		}

		
		// 1e-12 clamp removed to allow proper reverse bias convergence
		return val;
	}

	double pnjlim(double vnew, double vold, double vt, double vcrit) {
		// If the new voltage is safely below the critical threshold, or the step is tiny, allow it
		if ((vnew <= vcrit) || (std::abs(vnew - vold) < (vt + vt))) {
			return vnew;
		}

		// If the voltage is crossing into the explosive exponential region, clamp it logarithmically
		if (vold > 0.0) {
			double arg = 1.0 + (vnew - vold) / vt;
			if (arg > 0.0) {
				vnew = vold + vt * log(arg);
			} else {
				vnew = vcrit;
			}
		} else {
			vnew = vt * log(vnew / vt);
		}
        
		return vnew;
	}
}
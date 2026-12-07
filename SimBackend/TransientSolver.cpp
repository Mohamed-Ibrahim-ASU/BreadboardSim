#include "TransientSolver.h"
#include <algorithm>
#include <Windows.h>
TransientSolver::TransientSolver()
{
	VariableValues.push_back(std::vector<double>());
	times.push_back(0);
}

TransientSolver::TransientSolver(DCSolver init)
{
	NetVariables = init.NetVariables;
	ComponentVariables = init.ComponentVariables;
	VariableData = init.VariableData;
	VariableValues.push_back(init.VariableValues); 
	SolverCircuit = init.SolverCircuit;
	times.push_back(0);
	CacheVariableIndices();
}

TransientSolver::~TransientSolver() {
	ClearVariableIndices();
}

void TransientSolver::CacheVariableIndices() {
	for (const auto &entry : NetVariables) {
		entry.first->TransientOwner = this;
		entry.first->TransientVarIndex = entry.second;
	}
	for (const auto &entry : ComponentVariables) {
		entry.first->TransientOwner = this;
		entry.first->TransientVarIndex = entry.second;
	}
}

void TransientSolver::ClearVariableIndices() {
	for (const auto &entry : NetVariables) {
		Net *net = entry.first;
		if (net->TransientOwner == this) {
			net->TransientOwner = nullptr;
			net->TransientVarIndex = -1;
		}
	}
	for (const auto &entry : ComponentVariables) {
		Component *component = entry.first;
		if (component->TransientOwner == this) {
			component->TransientOwner = nullptr;
			component->TransientVarIndex = -1;
		}
	}
}

void TransientSolver::AddComponent(Component *c) {
	//Due to Kirchoff's Laws, for a component with n pins we only need n-1 equations

	ComponentVariables[c] = nextFreeVariable;
	c->TransientOwner = this;
	c->TransientVarIndex = nextFreeVariable;
	nextFreeVariable += c->GetNumberOfPins() - 1;

	for (int i = 0; i < c->GetNumberOfPins() - 1; i++) {
		VariableValues[0].push_back(0);
		VariableIdentifier id;
		id.type = VariableIdentifier::VariableType::COMPONENT;
		id.component = c;
		id.pin = i;
		VariableData[ComponentVariables[c] + i] = id;
	}
}

void TransientSolver::AddNet(Net *net) {
	NetVariables[net] = nextFreeVariable;
	net->TransientOwner = this;
	net->TransientVarIndex = nextFreeVariable;
	VariableValues[0].push_back(0);
	VariableIdentifier id;
	id.type = VariableIdentifier::VariableType::NET;
	id.net = net;
	VariableData[nextFreeVariable] = id;
	nextFreeVariable++;
}

double TransientSolver::GetNetVoltage(Net *net, int n) {
	if (net->IsFixedVoltage)
		return net->NetVoltage;
	if (n == -1) n = currentTick;
	const int index = (net->TransientOwner == this && net->TransientVarIndex >= 0)
		? net->TransientVarIndex : NetVariables[net];
	return VariableValues[n][index];
}

double TransientSolver::GetVarValue(int id, int tick) {
	if (tick == -1) tick = currentTick;
	return VariableValues[tick][id];
	
}

double TransientSolver::GetPinCurrent(Component *c, int pin, int n) {
	if (n == -1) n = currentTick;
	const int base = (c->TransientOwner == this && c->TransientVarIndex >= 0)
		? c->TransientVarIndex : ComponentVariables[c];
	const int currentCount = c->GetNumberOfPins() - 1;
	const auto &values = VariableValues[n];
	if (pin < currentCount)
		return values[base + pin];

	double sum = 0;
	for (int i = 0; i < currentCount; ++i)
		sum += values[base + i];
	return -sum;
}

int TransientSolver::GetCurrentTick() {
	return currentTick;
}

double TransientSolver::GetTimeAtTick(int n) {
	return times[n];
}

void TransientSolver::BuildTickTopology(int n) {
	CacheVariableIndices();
	varDataFlat.resize(n);
	rowColumnOffsets.resize(static_cast<std::size_t>(n) + 1);
	derivativeColumns.clear();

	for (int row = 0; row < n; ++row) {
		const VariableIdentifier &variable = VariableData[row];
		varDataFlat[row] = variable;
		rowColumnOffsets[row] = derivativeColumns.size();
		if (variable.type == VariableIdentifier::COMPONENT) {
			Component *component = variable.component;
			int firstColumn = ComponentVariables[component];
			int pinCount = component->GetNumberOfPins();
			for (int pin = 0; pin < pinCount; ++pin) {
				if (pin < pinCount - 1)
					derivativeColumns.push_back(firstColumn + pin);
				Net *net = component->PinConnections[pin];
				if (!net->IsFixedVoltage)
					derivativeColumns.push_back(NetVariables[net]);
			}
		} else {
			for (const NetConnection &connection : variable.net->connections) {
				Component *component = connection.component;
				int firstColumn = ComponentVariables[component];
				int currentCount = component->GetNumberOfPins() - 1;
				if (connection.pin < currentCount) {
					derivativeColumns.push_back(firstColumn + connection.pin);
				} else {
					for (int pin = 0; pin < currentCount; ++pin)
						derivativeColumns.push_back(firstColumn + pin);
				}
			}
		}
	}
	rowColumnOffsets[n] = derivativeColumns.size();
}

//This function is very similar to the function used to solve for a DC operating point.
//See report section 2.4.1
int TransientSolver::Tick(double tol, int maxIter, bool * convergenceFailureFlag) {
	clock_t startTime = clock();
	int n = VariableValues[currentTick].size();
	const std::size_t rowCount = static_cast<std::size_t>(n);
	if (varDataFlat.size() != rowCount || rowColumnOffsets.empty())
		BuildTickTopology(n);
	const std::size_t width = rowCount + 1;
	if (matrixRows.size() != rowCount) {
		matrixStorage.resize(rowCount * width);
		matrixRows.resize(rowCount);
	}
	double **matrix = matrixRows.data();
	double worstTol = 0;
	int i;
	int worstVar = -1;
	bool convergenceFailure = false;

	for (i = 0; i < maxIter; i++) {
		// Gaussian elimination permutes row pointers during each Newton update.
		for (int row = 0; row < n; ++row)
			matrixRows[row] = matrixStorage.data() + row * width;
		std::fill(matrixStorage.begin(), matrixStorage.end(), 0.0);
		for (int j = 0; j < n; ++j) {
			const VariableIdentifier &variable = varDataFlat[j];
			const std::size_t end = rowColumnOffsets[j + 1];
			if (variable.type == VariableIdentifier::COMPONENT) {
				Component *component = variable.component;
				matrix[j][n] = -component->TransientFunction(this, variable.pin);
				for (std::size_t entry = rowColumnOffsets[j]; entry < end; ++entry) {
					int column = derivativeColumns[entry];
					matrix[j][column] = component->TransientDerivative(this, variable.pin, varDataFlat[column]);
				}
			} else {
				Net *net = variable.net;
				matrix[j][n] = -net->TransientFunction(this);
				for (std::size_t entry = rowColumnOffsets[j]; entry < end; ++entry) {
					int column = derivativeColumns[entry];
					matrix[j][column] = net->TransientDerivative(this, varDataFlat[column]);
				}
			}
		}
		worstTol = 0;
	    worstVar = -1;
		for (int i = 0; i < n; i++) {
			if (abs(matrix[i][n]) > worstTol) {
				worstTol = abs(matrix[i][n]);
				worstVar = i;
			}
		}
		if (worstTol < tol) break;
		
		Math::newtonIteration(n, &(VariableValues[currentTick][0]), matrix);
		
		if (((clock() - startTime) / ((double)CLOCKS_PER_SEC)) > maxTickTime) {
			std::cerr << "Tick timeout t=" << GetTimeAtTick(GetCurrentTick()) << " e=" << worstTol << std::endl;
		
			convergenceFailure = true;
			break;
		}
	}
	if (i == maxIter) {
		std::cerr << "Interactive convergence failure t=" << GetTimeAtTick(GetCurrentTick()) << " e=" << worstTol << " var=" << worstVar << std::endl;
		VariableIdentifier vid = varDataFlat[worstVar];
		if (vid.type == VariableIdentifier::VariableType::NET)
			std::cerr << "  -> NET: " << vid.net->NetName << std::endl;
		else
			std::cerr << "  -> COMPONENT: " << vid.component->ComponentID << " pin " << vid.pin << std::endl;
		convergenceFailure = true;
	}
	if (convergenceFailure) {
		//Only concerned by convergence failures where e>1
		if (worstTol > 1) {
			if (convergenceFailureFlag != nullptr)
				*convergenceFailureFlag = true;
		}
	}

	return i;
}


void TransientSolver::RunInteractive(double simSpeed, double tol, int maxIter) {

    double currentTime = 0;
    bool firstRun = true;
    bool running = true;
    constexpr double minWallStep = 1e-4;
    constexpr double maxWallStep = 2e-3;
    constexpr double maxWallLag = 0.02;
    constexpr double spinWindow = 5e-4;
    constexpr double timerMargin = 3e-4;
    const double dtMin = simSpeed * minWallStep;
    const double dtMax = simSpeed * maxWallStep;
    double physicsDt = dtMin;
    int quietTicks = 0;
    constexpr int ticktimestoAvg = 1200;
    std::deque<double> ticktimes;
    double solveTimeSum = 0;
    std::clock_t lastUpdateTime = 0;
    LARGE_INTEGER freq, anchorWall;
    QueryPerformanceFrequency(&freq);
    const double countsPerSecond = static_cast<double>(freq.QuadPart);
    double anchorSim = 0;

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
    struct ScopedPaceTimer {
       HANDLE handle = CreateWaitableTimerExW(
           nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

       ~ScopedPaceTimer() {
          if (handle != nullptr)
             CloseHandle(handle);
       }
    } paceTimer;

    while (running) {
       currentTick++;
       nextTimestep = firstRun ? simSpeed / 10 : physicsDt;

       VariableValues.push_back(VariableValues[currentTick - 1]);
       times.push_back(0); // Placeholder, set dynamically below

       if (VariableValues.size() > bufferSize) {
          VariableValues.pop_front();
          times.pop_front();
          currentTick--;
       }

       LARGE_INTEGER startT, endT;
       QueryPerformanceCounter(&startT);

       bool convergenceFailure = false;
       int retries = 0;
       int iters = 0;

       //  ADAPTIVE TIMESTEP RETRY LOOP
       while (retries < 15) {
           convergenceFailure = false;
           // Safely calculate the absolute current time based on the last successful frame
           currentTime = times[currentTick - 1] + nextTimestep;
           times[currentTick] = currentTime;

           // Reset the Newton-Raphson guess to the last known good state.
           // Without this, a failed tick leaves corrupted garbage in the matrix.
           VariableValues[currentTick] = VariableValues[currentTick - 1];

           if (firstRun) {
              std::cerr << "simSpeed=" << simSpeed << " firstTimestep=" << nextTimestep << std::endl;
              std::cerr << "firstRun tick: currentTick=" << currentTick 
                      << " t[currentTick]=" << times[currentTick] 
                      << " t[currentTick-1]=" << times[currentTick-1] 
                      << " DT=" << (times[currentTick] - times[currentTick-1]) << std::endl;
              try { Tick(tol, maxIter); } catch (...) {}
              break; // Do not adaptive-step the first run initialization
           } 
           else {
              try {
                 iters = Tick(tol, maxIter, &convergenceFailure);
              }
              catch (std::runtime_error *e) {
                 std::cerr << "RUNTIME ERROR AT T=" << currentTime << " : " << e->what() << std::endl;
                 SolverCircuit->ReportError("EXCEPTION", true);
                 running = false;
                 break;
              }
           }

           if (!convergenceFailure) {
               break; 
           }

           // The matrix failed to converge (e.g., hit 200 iterations).
           // Cut the physical timestep in half and try again from the safe state.
           nextTimestep /= 2.0;
           retries++;
           std::cerr << "Matrix gridlock at t=" << currentTime << ". Cutting timestep to " << nextTimestep << " (Retry " << retries << ")" << std::endl;
       }

       QueryPerformanceCounter(&endT);
       const double solveTime = (endT.QuadPart - startT.QuadPart) / countsPerSecond;
       ticktimes.push_back(solveTime);
       solveTimeSum += solveTime;
       if (ticktimes.size() > ticktimestoAvg) {
          solveTimeSum -= ticktimes.front();
          ticktimes.pop_front();
       }
       averageTickTime = solveTimeSum / ticktimes.size();
       totalNumberOfTicks++;

       if (convergenceFailure && running) {
           std::cerr << "FATAL: Timestep too small to resolve. Halting cleanly." << std::endl;
           SolverCircuit->ReportError("CONVERGENCE", false); 
           physicsDt = dtMin;
           quietTicks = 0;
       } else if (!firstRun && running) {
           const auto &current = VariableValues[currentTick];
           const auto &previous = VariableValues[currentTick - 1];
           double maxDelta = 0;
           for (std::size_t k = 0; k < current.size(); ++k)
               maxDelta = (std::max)(maxDelta, std::abs(current[k] - previous[k]));

           double maxCurvature = 0.0;
           if (currentTick >= 2) {
               const auto &prev2 = VariableValues[currentTick - 2];
               const double dtCurr = times[currentTick] - times[currentTick - 1];
               const double dtPrev = (std::max)(times[currentTick - 1] - times[currentTick - 2], 1e-15);
               const double dtRatio = dtCurr / dtPrev;
               for (std::size_t k = 0; k < current.size(); ++k) {
                   const double dCurr = current[k] - previous[k];
                   const double dPrev = previous[k] - prev2[k];
                   maxCurvature = (std::max)(maxCurvature, std::abs(dCurr - dPrev * dtRatio));
               }
           }

           if (retries > 0 || iters >= 4 || maxDelta > 0.05 || maxCurvature > 0.01) {
               quietTicks = 0;
               physicsDt = (std::max)(nextTimestep * 0.5, dtMin);
           } else {
               if (iters <= 1 && maxDelta < 0.005 && maxCurvature < 0.002) {
                   if (quietTicks < 8)
                       ++quietTicks;
               } else {
                   quietTicks = 0;
               }

               if (quietTicks >= 8)
                   physicsDt = (std::min)(nextTimestep * 1.25, dtMax);
               else
                   physicsDt = (std::max)(dtMin, (std::min)(nextTimestep, dtMax));
           }
       }
       //  END ADAPTIVE TIMESTEP 

       if (!firstRun) {
          if (((clock() - lastUpdateTime) / ((double)CLOCKS_PER_SEC)) > 2e-3) {
             if (InteractiveCallback != nullptr) {
                (*InteractiveCallback)(this);
             }
             lastUpdateTime = clock(); 
          }
       }

       if (firstRun) {
          VariableValues.erase(VariableValues.end() - 1);
          times.erase(times.end() - 1);
          currentTick--;
          anchorSim = times[currentTick];
          QueryPerformanceCounter(&anchorWall);
          firstRun = false;
       } else if (running && simSpeed > 0.0) {
          LARGE_INTEGER now;
          QueryPerformanceCounter(&now);
          double wallElapsed = (now.QuadPart - anchorWall.QuadPart) / countsPerSecond;
          const double targetSimTime = anchorSim + simSpeed * wallElapsed;
          if (targetSimTime - currentTime > simSpeed * maxWallLag) {
             anchorWall = now;
             anchorSim = currentTime;
          } else if (currentTime > targetSimTime) {
             const double deadline = (currentTime - anchorSim) / simSpeed;
             while (wallElapsed < deadline) {
                const double remaining = deadline - wallElapsed;
                if (paceTimer.handle != nullptr && remaining > timerMargin) {
                   LARGE_INTEGER dueTime;
                   dueTime.QuadPart = -static_cast<LONGLONG>((remaining - timerMargin) * 1e7);
                   if (dueTime.QuadPart < 0 && SetWaitableTimer(paceTimer.handle, &dueTime, 0, nullptr, nullptr, FALSE))
                      WaitForSingleObject(paceTimer.handle, INFINITE);
                   else
                      SwitchToThread();
                } else if (paceTimer.handle == nullptr && remaining > spinWindow) {
                   SwitchToThread();
                } else {
                   YieldProcessor();
                }
                QueryPerformanceCounter(&now);
                wallElapsed = (now.QuadPart - anchorWall.QuadPart) / countsPerSecond;
             }
          }
       }
    }
};

bool TransientSolver::RampUp(std::map<Net *, double> originalVoltages, double tol, int maxIter) {
	double currentTime = 0;
	bool firstRun = true;
	bool status = true;
	for(int i = 0; i < 10; i++) {
		currentTick++;
		nextTimestep = 1e-3;
		currentTime += nextTimestep;
		VariableValues.push_back(VariableValues[currentTick - 1]);
		times.push_back(currentTime);

		 
		if (firstRun) {
			try {
				Tick(tol, maxIter);
			}
			catch (std::runtime_error *e) {
				//Runtime errors are common on the first tick and can safely be ignored.
			}
		}
		else {
			int iter = Tick(tol, maxIter);
			if (iter == maxIter) {
				std::cerr << "Source ramp convergence failure at t=" << currentTime << std::endl;
				status = false;
			}
				
		}


		//Ramp up fixed voltage nets
		for (const auto& net : originalVoltages) {
				Net *vNet = net.first;
			if (abs(vNet->NetVoltage) < abs(net.second))
				vNet->NetVoltage += net.second * 0.1;
		}

		if (firstRun) {
			VariableValues.erase(VariableValues.end() - 1);
			times.erase(times.end() - 1);
			currentTick--;
			firstRun = false;
		}
	}
	return status;
}

void TransientSolver::Reset() {
	ClearVariableIndices();
	varDataFlat.clear();
	rowColumnOffsets.clear();
	derivativeColumns.clear();
	VariableValues.clear();
	nextTimestep = 0;
	currentTick = 0;
	VariableValues.push_back(std::vector<double>());
	times.push_back(0);
}

void TransientSolver::RequestTimestep(double deltaT) {
	if (deltaT < nextTimestep)
		nextTimestep = deltaT;
}

void TransientSolver::SetNetVoltageGuess(Net *net, double value) {
	VariableValues[currentTick][NetVariables[net]] = value;
}
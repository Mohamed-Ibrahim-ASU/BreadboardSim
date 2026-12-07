#include "PassiveComponents.h"

#include <algorithm>
#include <cmath>

namespace {
	constexpr double MinHistoryStep = 1e-12;

	double HistoryStep(TransientSolver *solver, int tick) {
		return std::max(solver->GetTimeAtTick(tick) - solver->GetTimeAtTick(tick - 1), MinHistoryStep);
	}
}

std::string Inductor::GetComponentType() {
	return "IND";
}

int Inductor::GetNumberOfPins() {
	return 2;
}

void Inductor::SetParameters(ParameterSet params) {
	double inductance = params.getDouble("ind", Inductance);
	double resistance = params.getDouble("rser", SeriesResistance);
	if (std::isfinite(inductance))
		Inductance = std::max(inductance, 1e-12);
	if (std::isfinite(resistance))
		SeriesResistance = std::max(resistance, 1e-6);
}

double Inductor::DCFunction(DCSolver *solver, int f) {
	if (f != 0)
		return 0;

	double voltage = solver->GetNetVoltage(PinConnections[0]) - solver->GetNetVoltage(PinConnections[1]);
	return voltage - SeriesResistance * solver->GetPinCurrent(this, 0);
}

double Inductor::DCDerivative(DCSolver *, int f, VariableIdentifier var) {
	if (f != 0)
		return 0;
	if (var.type == VariableIdentifier::NET)
		return (var.net == PinConnections[0]) - (var.net == PinConnections[1]);
	return (var.component == this && var.pin == 0) ? -SeriesResistance : 0;
}

double Inductor::TransientFunction(TransientSolver *solver, int f) {
	if (f != 0)
		return 0;

	double voltage = solver->GetNetVoltage(PinConnections[0]) - solver->GetNetVoltage(PinConnections[1]);
	double current = solver->GetPinCurrent(this, 0);
	double residual = voltage - SeriesResistance * current;
	int tick = solver->GetCurrentTick();
	if (tick == 0)
		return residual;

	double previousCurrent = solver->GetPinCurrent(this, 0, tick - 1);
	double step = HistoryStep(solver, tick);
	return residual - (Inductance / step) * (current - previousCurrent);
}

double Inductor::TransientDerivative(TransientSolver *solver, int f, VariableIdentifier var) {
	double derivative = DCDerivative(nullptr, f, var);
	int tick = solver->GetCurrentTick();
	if (f == 0 && tick > 0 && var.type == VariableIdentifier::COMPONENT && var.component == this && var.pin == 0)
		derivative -= Inductance / HistoryStep(solver, tick);
	return derivative;
}

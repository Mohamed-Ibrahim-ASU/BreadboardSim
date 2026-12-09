#include "PassiveComponents.h"

#include <cmath>

namespace {
	// Analog terminals, select, active-low enable, and supply references.
	enum Pin { A, B, Select, Enable, Ground, NegativeRail, Supply, PinCount };
}

std::string AnalogSwitch::GetComponentType() {
	return "ASW";
}

int AnalogSwitch::GetNumberOfPins() {
	return PinCount;
}

void AnalogSwitch::SetParameters(ParameterSet params) {
	double on = params.getDouble("ron", OnResistance);
	double off = params.getDouble("roff", OffResistance);
	if (std::isfinite(on) && on > 0)
		OnResistance = on;
	if (std::isfinite(off) && off >= OnResistance)
		OffResistance = off;
	SelectHigh = params.getDouble("select", SelectHigh) != 0;
}

template<class Solver> double AnalogSwitch::Resistance(Solver *solver) const {
	double ground = solver->GetNetVoltage(PinConnections[Ground]);
	double supply = solver->GetNetVoltage(PinConnections[Supply]);
	double vee = solver->GetNetVoltage(PinConnections[NegativeRail]);
	double threshold = ground + (supply - ground) / 2;
	bool enabled = supply > ground && vee <= ground &&
		solver->GetNetVoltage(PinConnections[Enable]) < threshold;
	bool selected = solver->GetNetVoltage(PinConnections[Select]) >= threshold;
	return enabled && selected == SelectHigh ? OnResistance : OffResistance;
}

template<class Solver> double AnalogSwitch::Function(Solver *solver, int f) {
	double current = solver->GetPinCurrent(this, f);
	if (f == A)
		return solver->GetNetVoltage(PinConnections[A]) - solver->GetNetVoltage(PinConnections[B])
			- Resistance(solver) * current;
	if (f == B)
		return current + solver->GetPinCurrent(this, A);
	return current;
}

template<class Solver> double AnalogSwitch::Derivative(Solver *solver, int f, VariableIdentifier var) {
	if (var.type == VariableIdentifier::NET) {
		if (f == A)
			return (var.net == PinConnections[A]) - (var.net == PinConnections[B]);
		return 0;
	}
	if (var.component != this)
		return 0;
	if (f == A)
		return var.pin == A ? -Resistance(solver) : 0;
	return var.pin == f || (f == B && var.pin == A) ? 1 : 0;
}

double AnalogSwitch::DCFunction(DCSolver *solver, int f) {
	return Function(solver, f);
}

double AnalogSwitch::TransientFunction(TransientSolver *solver, int f) {
	return Function(solver, f);
}

double AnalogSwitch::DCDerivative(DCSolver *solver, int f, VariableIdentifier var) {
	return Derivative(solver, f, var);
}

double AnalogSwitch::TransientDerivative(TransientSolver *solver, int f, VariableIdentifier var) {
	return Derivative(solver, f, var);
}

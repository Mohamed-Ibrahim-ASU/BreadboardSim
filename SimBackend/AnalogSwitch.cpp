#include "PassiveComponents.h"

#include <cmath>

namespace {
	// Analog terminals, select, active-low enable, and supply references.
	enum Pin { A, B, Select, Enable, Ground, NegativeRail, Supply, BiasGround, PinCount };
	constexpr double BiasResistance = 1e9;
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
	double reference = solver->GetNetVoltage(PinConnections[BiasGround]);
	double voltage = solver->GetNetVoltage(PinConnections[f]) - reference;
	if (f == A) {
		double otherVoltage = solver->GetNetVoltage(PinConnections[B]) - reference;
		return voltage - otherVoltage - Resistance(solver) * (current - voltage / BiasResistance);
	}
	if (f == B) {
		double otherVoltage = solver->GetNetVoltage(PinConnections[A]) - reference;
		// The path current cancels when summing the two terminal currents.
		return voltage + otherVoltage - BiasResistance * (current + solver->GetPinCurrent(this, A));
	}
	return voltage - BiasResistance * current;
}

template<class Solver> double AnalogSwitch::Derivative(Solver *solver, int f, VariableIdentifier var) {
	if (var.type == VariableIdentifier::NET) {
		const int reference = var.net == PinConnections[BiasGround];
		const int ownPin = var.net == PinConnections[f];
		if (f == A) {
			const int otherPin = var.net == PinConnections[B];
			return ownPin - otherPin + (ownPin - reference) * (Resistance(solver) / BiasResistance);
		}
		if (f == B)
			return ownPin + (var.net == PinConnections[A]) - 2 * reference;
		return ownPin - reference;
	}
	if (var.component != this)
		return 0;
	if (f == A)
		return var.pin == A ? -Resistance(solver) : 0;
	return var.pin == f || (f == B && var.pin == A) ? -BiasResistance : 0;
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

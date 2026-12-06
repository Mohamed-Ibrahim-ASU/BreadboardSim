#include "LogicGates.h"
#include <algorithm> //For copy()
LogicGate::LogicGate(std::string type) {
	TypeName = type;
	ThisGate = gates[type];
	StateVars = new int[ThisGate.numberOfStateVars];
	OutputStates = new bool[ThisGate.numberOfOutputs];
	InputStates = new bool[ThisGate.numberOfInputs];
	LastInputStates = new bool[ThisGate.numberOfInputs];
	for (int i = 0; i < ThisGate.numberOfStateVars;i++) {
		StateVars[i] = 0;
	}
	for (int i = 0; i < ThisGate.numberOfInputs; i++) {
		InputStates[i] = false;
		LastInputStates[i] = false;
	}
}

std::string LogicGate::GetComponentType() {
	return std::string("LOGIC_").append(TypeName);
}

int LogicGate::GetNumberOfPins() {
	return ThisGate.numberOfInputs + ThisGate.numberOfOutputs + 2;
}

void LogicGate::SetParameters(ParameterSet params) {
	TTL = params.getDouble("ttl", TTL) != 0;
	CMOS = params.getDouble("cmos", CMOS) != 0;
	if ((TTL || CMOS) && SampleTime < 0 && ThisGate.numberOfStateVars == 2)
		StateVars[1] = -1; // Seed edge detectors from the operating point.
	InputThreshold = params.getDouble("vth", InputThreshold);
	Hysteresis = params.getDouble("vhyst", Hysteresis);
	InputResistance = params.getDouble("rin", InputResistance);
	OutputResistance = params.getDouble("rout", OutputResistance);
	HighResistance = params.getDouble("rhigh", TTL ? 120 : OutputResistance);
	HighDrop = params.getDouble("vdrop", TTL ? 1.4 : 0);
	OpenCollectorMask = static_cast<int>(params.getDouble("oc", OpenCollectorMask));
}

template<class ReadVoltage> void LogicGate::ReadFamilyInputs(ReadVoltage voltage) {
	int ground = GetNumberOfPins() - 2;
	double groundVoltage = voltage(PinConnections[ground]);
	double supply = voltage(PinConnections[ground + 1]) - groundVoltage;
	Powered = supply >= (TTL ? 4.0 : 3.0);
	double threshold = CMOS ? supply / 2 : InputThreshold;
	for (int i = 0; i < ThisGate.numberOfInputs; ++i) {
		double trip = threshold + (LastInputStates[i] ? -Hysteresis : Hysteresis);
		InputStates[i] = voltage(PinConnections[i]) - groundVoltage > trip;
	}
}

void LogicGate::GetOutputDrive(int f, int &reference, double &offset, double &resistance) {
	int output = f - ThisGate.numberOfInputs;
	bool high = OutputStates[output];
	reference = GetNumberOfPins() - 2;
	offset = 0;
	resistance = OutputResistance;
	if (!Powered || (high && (OpenCollectorMask & (1 << output)))) {
		resistance = 1e9;
	} else if (high) {
		++reference;
		offset = -HighDrop;
		resistance = HighResistance;
	} else if (TTL) {
		offset = 0.15;
	}
}

template<class Solver> double LogicGate::FamilyFunction(Solver *solver, int f) {
	int ground = GetNumberOfPins() - 2;
	if (f == ground) {
		double current = solver->GetPinCurrent(this, ground);
		for (int pin = 0; pin < ground; ++pin) {
			int reference = TTL ? ground + 1 : ground;
			double offset, resistance;
			if (pin >= ThisGate.numberOfInputs)
				GetOutputDrive(pin, reference, offset, resistance);
			if (reference == ground)
				current += solver->GetPinCurrent(this, pin);
		}
		return current;
	}
	int reference = TTL ? ground + 1 : ground;
	double offset = 0, resistance = InputResistance;
	if (f >= ThisGate.numberOfInputs)
		GetOutputDrive(f, reference, offset, resistance);
	return (solver->GetNetVoltage(PinConnections[f]) - solver->GetNetVoltage(PinConnections[reference]) - offset)
		- resistance * solver->GetPinCurrent(this, f);
}

double LogicGate::FamilyDerivative(int f, VariableIdentifier var) {
	int ground = GetNumberOfPins() - 2;
	int pin = f == ground ? var.pin : f;
	if (f == ground && (var.type != var.COMPONENT || var.component != this))
		return 0;
	if (pin == ground)
		return 1;
	int reference = TTL ? ground + 1 : ground;
	double offset, resistance = InputResistance;
	if (pin >= ThisGate.numberOfInputs)
		GetOutputDrive(pin, reference, offset, resistance);
	if (f == ground)
		return reference == ground ? 1 : 0;
	if (var.type == var.COMPONENT)
		return var.component == this && var.pin == f ? -resistance : 0;
	return (var.net == PinConnections[f] ? 1 : 0) - (var.net == PinConnections[reference] ? 1 : 0);

}

double LogicGate::DCFunction(DCSolver *solver, int f) {
	if (TTL || CMOS) {
		ReadFamilyInputs([solver](Net *net) { return solver->GetNetVoltage(net); });
		ThisGate.function(InputStates, OutputStates, StateVars, false);
		return FamilyFunction(solver, f);
	}

	int groundPin = ThisGate.numberOfInputs + ThisGate.numberOfOutputs;
	int supplyPin = groundPin + 1;

	for (int i = 0; i < ThisGate.numberOfInputs; i++) {
		if (LastInputStates[i]) {
			InputStates[i] = ((solver->GetNetVoltage(PinConnections[i]) - solver->GetNetVoltage(PinConnections[groundPin])) > (InputThreshold - Hysteresis));
		}
		else {
			InputStates[i] = ((solver->GetNetVoltage(PinConnections[i]) - solver->GetNetVoltage(PinConnections[groundPin])) > (InputThreshold + Hysteresis));

		}
	}

	(*ThisGate.function)(InputStates, OutputStates, StateVars, false);

	if (f < ThisGate.numberOfInputs) { //Input eqns
		return solver->GetPinCurrent(this, f) - (solver->GetNetVoltage(PinConnections[f]) - solver->GetNetVoltage(PinConnections[groundPin])) / InputResistance;
	}
	else if (f < groundPin) { //Output eqns
		if (OutputStates[f - ThisGate.numberOfInputs])
			return (solver->GetNetVoltage(PinConnections[f]) - solver->GetNetVoltage(PinConnections[supplyPin]) - OutputResistance * solver->GetPinCurrent(this, f));
		else
			return (solver->GetNetVoltage(PinConnections[f]) - solver->GetNetVoltage(PinConnections[groundPin]) + OutputResistance * solver->GetPinCurrent(this, f));
	}
	else { //Ground pin eqn
		double L = solver->GetPinCurrent(this, groundPin);
		double R = 0;
		for (int i = 0; i < ThisGate.numberOfInputs; i++) {
			R -= solver->GetPinCurrent(this, i);
		}
		for (int i = ThisGate.numberOfInputs; i < groundPin; i++) {
			if (!OutputStates[i - ThisGate.numberOfInputs])
				R -= solver->GetPinCurrent(this, i);
		}
		return L - R;
	}
}

double LogicGate::DCDerivative(DCSolver *solver, int f, VariableIdentifier var) {
	if (TTL || CMOS)
		return FamilyDerivative(f, var);
	//bool *inputStates = new bool[ThisGate.numberOfInputs];
	//bool *outputStates = new bool[ThisGate.numberOfOutputs];

	int groundPin = ThisGate.numberOfInputs + ThisGate.numberOfOutputs;
	int supplyPin = groundPin + 1;

	/*for (int i = 0; i < ThisGate.numberOfInputs; i++) {
		inputStates[i] = ((solver->GetNetVoltage(PinConnections[i]) - solver->GetNetVoltage(PinConnections[groundPin])) > threshold);
	}

	(*ThisGate.function)(inputStates, outputStates, stateVars);*/

	if (f < ThisGate.numberOfInputs) { //Input eqns
		if (var.type == var.COMPONENT && var.component == this && var.pin == f)
			return 1;
		if (var.type == var.NET && var.net == PinConnections[f])
			return -1 / InputResistance;
		if (var.type == var.NET && var.net == PinConnections[groundPin])
			return 1 / InputResistance;
	}
	else if (f < groundPin) { //Output eqns
		if (OutputStates[f - ThisGate.numberOfInputs]) {
			if (var.type == var.NET && var.net == PinConnections[f])
				return 1;
			if (var.type == var.NET && var.net == PinConnections[supplyPin])
				return -1;
			if (var.type == var.COMPONENT && var.component == this && var.pin == f) 
				return -OutputResistance;
			
		}
		else {
			if (var.type == var.NET && var.net == PinConnections[f])
				return 1;
			if (var.type == var.NET && var.net == PinConnections[groundPin])
				return -1;
			if (var.type == var.COMPONENT && var.component == this && var.pin == f) 
				return OutputResistance;
			
		}
	}
	else { //Ground pin eqn
		if (var.type == var.COMPONENT && var.component == this && var.pin == groundPin)
			return 1;
		if (var.type == var.COMPONENT && var.component == this && var.pin < ThisGate.numberOfInputs)
			return 1;
		if (var.type == var.COMPONENT && var.component == this && var.pin < groundPin)
			if (!OutputStates[var.pin - ThisGate.numberOfInputs])
				return 1;
	}
	return 0;
}


double LogicGate::TransientFunction(TransientSolver *solver, int f) {
	if (TTL || CMOS) {
		// Sample the previous converged tick once, including when the current step is retried.
		int previous = solver->GetCurrentTick() - 1;
		double sampledTime = solver->GetTimeAtTick(previous);
		if (sampledTime != SampleTime) {
			ReadFamilyInputs([solver, previous](Net *net) { return solver->GetNetVoltage(net, previous); });
			std::copy(InputStates, InputStates + ThisGate.numberOfInputs, LastInputStates);
			if (Powered)
				ThisGate.function(InputStates, OutputStates, StateVars, true);
			else if (ThisGate.numberOfStateVars == 2) {
				StateVars[0] = 0;
				StateVars[1] = -1;
			}
			SampleTime = sampledTime;
		}
		ReadFamilyInputs([solver](Net *net) { return solver->GetNetVoltage(net); });
		ThisGate.function(InputStates, OutputStates, StateVars, false);
		return FamilyFunction(solver, f);
	}
	//bool *inputStates = new bool[ThisGate.numberOfInputs];
	//bool *outputStates = new bool[ThisGate.numberOfOutputs];

	int groundPin = ThisGate.numberOfInputs + ThisGate.numberOfOutputs;
	int supplyPin = groundPin + 1;

	if (solver->GetTimeAtTick(solver->GetCurrentTick())  > LastTime) {
		(*ThisGate.function)(InputStates, OutputStates, StateVars, true);
		LastTime = solver->GetTimeAtTick(solver->GetCurrentTick());
		(*ThisGate.function)(InputStates, OutputStates, StateVars, false);

	}

	for (int i = 0; i < ThisGate.numberOfInputs; i++) {
		if (LastInputStates[i]) {
			InputStates[i] = ((solver->GetNetVoltage(PinConnections[i]) - solver->GetNetVoltage(PinConnections[groundPin])) >(InputThreshold - Hysteresis));
		}
		else {
			InputStates[i] = ((solver->GetNetVoltage(PinConnections[i]) - solver->GetNetVoltage(PinConnections[groundPin])) > (InputThreshold + Hysteresis));

		}
	}
	//std::copy(inputStates, inputStates + ThisGate.numberOfInputs, lastInputStates);

	(*ThisGate.function)(InputStates, OutputStates, StateVars, false);

	if (f < ThisGate.numberOfInputs) { //Input eqns
		return solver->GetPinCurrent(this, f) - (solver->GetNetVoltage(PinConnections[f]) - solver->GetNetVoltage(PinConnections[groundPin])) / InputResistance;
	}
	else if (f < groundPin) { //Output eqns
		if (OutputStates[f - ThisGate.numberOfInputs])
			return (solver->GetNetVoltage(PinConnections[f]) - solver->GetNetVoltage(PinConnections[supplyPin]) - OutputResistance * solver->GetPinCurrent(this, f));
		else
			return (solver->GetNetVoltage(PinConnections[f]) - solver->GetNetVoltage(PinConnections[groundPin]) + OutputResistance * solver->GetPinCurrent(this, f));
	}
	else { //Ground pin eqn
		double L = solver->GetPinCurrent(this, groundPin);
		double R = 0;
		for (int i = 0; i < ThisGate.numberOfInputs; i++) {
			R -= solver->GetPinCurrent(this, i);
		}
		for (int i = ThisGate.numberOfInputs; i < groundPin; i++) {
			if (!OutputStates[i - ThisGate.numberOfInputs])
				R -= solver->GetPinCurrent(this, i);
		}
		return L - R;
	}
}

double LogicGate::TransientDerivative(TransientSolver *solver, int f, VariableIdentifier var) {
	if (TTL || CMOS)
		return FamilyDerivative(f, var);
	//bool *inputStates = new bool[ThisGate.numberOfInputs];
	//bool *outputStates = new bool[ThisGate.numberOfOutputs];

	int groundPin = ThisGate.numberOfInputs + ThisGate.numberOfOutputs;
	int supplyPin = groundPin + 1;

	/*for (int i = 0; i < ThisGate.numberOfInputs; i++) {
		inputStates[i] = ((solver->GetNetVoltage(PinConnections[i]) - solver->GetNetVoltage(PinConnections[groundPin])) > threshold);
	}

	(*ThisGate.function)(inputStates, outputStates, stateVars);*/

	if (f < ThisGate.numberOfInputs) { //Input eqns
		if (var.type == var.COMPONENT && var.component == this && var.pin == f)
			return 1;
		if (var.type == var.NET && var.net == PinConnections[f])
			return -1/InputResistance;
		if (var.type == var.NET && var.net == PinConnections[groundPin])
			return 1 / InputResistance;
	}
	else if (f < groundPin) { //Output eqns
		if (OutputStates[f - ThisGate.numberOfInputs]) {
			if (var.type == var.NET && var.net == PinConnections[f])
				return 1;
			if (var.type == var.NET && var.net == PinConnections[supplyPin])
				return -1;
			if (var.type == var.COMPONENT && var.component == this && var.pin == f)
				return -OutputResistance;

		}
		else {
			if (var.type == var.NET && var.net == PinConnections[f])
				return 1;
			if (var.type == var.NET && var.net == PinConnections[groundPin])
				return -1;
			if (var.type == var.COMPONENT && var.component == this && var.pin == f)
				return OutputResistance;
		}
	}
	else { //Ground pin eqn
		if (var.type == var.COMPONENT && var.component == this && var.pin == groundPin)
			return 1;
		if (var.type == var.COMPONENT && var.component == this && var.pin < ThisGate.numberOfInputs)
			return 1;
		if (var.type == var.COMPONENT && var.component == this && var.pin < groundPin)
			if (!OutputStates[var.pin - ThisGate.numberOfInputs])
				return 1;
	}
	return 0;
}
void LogicFunctions::AND(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	outputs[0] = inputs[0] && inputs[1];
}

void LogicFunctions::OR(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	outputs[0] = inputs[0] || inputs[1];
}

void LogicFunctions::XOR(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	outputs[0] = (inputs[0] != inputs[1]);
}

void LogicFunctions::NOT(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	outputs[0] = !inputs[0];
}

void LogicFunctions::NAND(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	outputs[0] = !(inputs[0] && inputs[1]);
}

void LogicFunctions::NOR(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	outputs[0] = !(inputs[0] || inputs[1]);
}

void LogicFunctions::XNOR(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	outputs[0] = (inputs[0] == inputs[1]);
}

/*
See report section 2.4.4.1
Inputs: D, CLK, S, R
Outputs: Q, Q'
State Vars: 2, state and last clock value
*/
void LogicFunctions::D_FLIP_FLOP(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	if (startOfTick) {
		if (inputs[2]) {
			stateVars[0] = true;
		}
		else if (inputs[3]) {
			stateVars[0] = false;
		}
		else if (inputs[1] && !stateVars[1]){
			stateVars[0] = inputs[0];
		}
		stateVars[1] = inputs[1];
	}
	else {
		outputs[0] = stateVars[0];
		outputs[1] = !stateVars[0];
	}
}

/*
See report section 2.4.4.2
Inputs: CLK, INHIBIT, RESET
Outputs: Q0-Q9, CARRY
State Vars: 2, counter value and last clock value
*/
void LogicFunctions::DCOUNTER(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	if (startOfTick) {
		if (inputs[2]) {
			stateVars[0] = 0;
		}
		else if (inputs[0] && !inputs[1] && !stateVars[1]){
			stateVars[0] = (stateVars[0] + 1) % 10;
		}
		stateVars[1] = inputs[0];
	}
	else {
		for (int i = 0; i < 10; i++) {
			if (stateVars[0] == i) {
				outputs[i] = true;
			}
			else {
				outputs[i] = false;
			}
		}
		if (stateVars[0] < 5) {
			outputs[10] = true;
		}
		else {
			outputs[10] = false;
		}
	}

};
/*
See report section 2.4.4.3
Inputs: CLK, RESET
Outputs: Q1-Q7
State Vars: 1, counter value and last clock value
*/
void LogicFunctions::BRCOUNTER(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	if (startOfTick) {
		if (inputs[1]) {
			stateVars[0] = 0;
		}
		else if (!inputs[0] && stateVars[1] == 1){
			stateVars[0] = (stateVars[0] + 1) % 128;
		}
		stateVars[1] = inputs[0];
	}
	else {
		for (int i = 0; i < 7; i++) {
			if ((stateVars[0] & (1 << i)) != 0) {
				outputs[i] = true;
			}
			else {
				outputs[i] = false;
			}
		}
	}
}

/*
Inputs: R, S
Outputs Q, Q'
State vars: 1, set or reset
*/
void LogicFunctions::RS_FLIP_FLOP(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	if (startOfTick) {
		if (inputs[0]) {
			stateVars[0] = false;
		}
		else if (inputs[1]){
			stateVars[0] = true;
		}
	}
	else {
		outputs[0] = stateVars[0];
		outputs[1] = !stateVars[0];
	}
}


//7-segment display patterns
//NB: in order abcdefg
bool segments[10][7] = { { 1, 1, 1, 1, 1, 1, 0 },
{ 0, 1, 1, 0, 0, 0, 0 },
{ 1, 1, 0, 1, 1, 0, 1 },
{ 1, 1, 1, 1, 0, 0, 1 },
{ 0, 1, 1, 0, 0, 1, 1 },
{ 1, 0, 1, 1, 0, 1, 1 },
{ 0, 0, 1, 1, 1, 1, 1 },
{ 1, 1, 1, 0, 0, 0, 0 },
{ 1, 1, 1, 1, 1, 1, 1 },
{ 1, 1, 1, 0, 0, 1, 1 } };

//Used for the 7-segment decoder: gets the current BCD value
int GetInputPortValue(bool *inputs) {
	int val = 0; 
	for (int i = 0; i < 4; i++) {
		if (inputs[i])
			val += (1 << i);
	}
	return val;
}

/*
Inputs: BCD A-D, /Latch, /Blank, /Lamp Test
Outputs: 7-segment display outputs in order a-g
State vars: 0 - stored value
*/
void LogicFunctions::DISPDECODER(bool *inputs, bool *outputs, int* stateVars, bool startOfTick) {
	if (startOfTick) {
		if (!inputs[4]) {
			//std::cerr << "ip: " << GetInputPortValue(inputs) << std::endl;

			stateVars[0] = GetInputPortValue(inputs);
		}
	}
	else {
		int numberToDisplay;
		if (!inputs[6]) {
			numberToDisplay = 8;
		}
		else {
			numberToDisplay = stateVars[0];
		}
		//std::cerr << numberToDisplay << std::endl;
		if (inputs[5] && (numberToDisplay >= 0) && (numberToDisplay <= 9)) {
			std::copy(segments[numberToDisplay], segments[numberToDisplay] + 7, outputs);
		}
		else {
			for (int i = 0; i < 7; i++)
				outputs[i] = false;
		}
	}
}



namespace {
	void And3(bool *in, bool *out, int *, bool) {
		out[0] = in[0] && in[1] && in[2];
	}

	void Nand3(bool *in, bool *out, int *, bool) {
		And3(in, out, nullptr, false);
		out[0] = !out[0];
	}

	void Nor3(bool *in, bool *out, int *, bool) {
		out[0] = !(in[0] || in[1] || in[2]);
	}

	void And4(bool *in, bool *out, int *, bool) {
		out[0] = in[0] && in[1] && in[2] && in[3];
	}

	void Or4(bool *in, bool *out, int *, bool) {
		out[0] = in[0] || in[1] || in[2] || in[3];
	}

	// /PRE, /CLR, CLK, D (or J, K). A clock of -1 has yet to be sampled.
	template<bool JK> void TtlFlipFlop(bool *in, bool *out, int *state, bool sample) {
		bool preset = !in[0], clear = !in[1], clock = in[2];
		if (sample) {
			if (preset || clear)
				state[0] = preset;
			else if (state[1] == (JK ? 1 : 0) && clock == !JK)
				state[0] = JK ? (state[0] ? !in[4] : in[3]) : in[3];
			state[1] = clock;
		}
		out[0] = preset || (!clear && state[0]);
		out[1] = clear || (!preset && !state[0]);
	}

	// CLK, R0(1), R0(2). Four stages wired in XML preserve the separate A/B clocks.
	void RippleStage(bool *in, bool *out, int *state, bool sample) {
		bool reset = in[1] && in[2];
		if (sample) {
			if (reset)
				state[0] = 0;
			else if (state[1] == 1 && !in[0])
				state[0] ^= 1;
			state[1] = in[0];
		}
		out[0] = !reset && state[0];
	}

	void WriteBits(int value, bool *out, int count) {
		for (int bit = 0; bit < count; ++bit)
			out[bit] = (value & (1 << bit)) != 0;
	}

	// A-D, CLK, /CLR, /LOAD, ENP, ENT. Output order is QA-QD, RCO.
	void Counter161(bool *in, bool *out, int *state, bool sample) {
		if (sample) {
			if (!in[5])
				state[0] = 0;
			else if (in[4] && state[1] == 0) {
				if (!in[6])
					state[0] = GetInputPortValue(in);
				else if (in[7] && in[8])
					state[0] = (state[0] + 1) & 15;
			}
			state[1] = in[4];
		}
		int count = in[5] ? state[0] : 0;
		WriteBits(count, out, 4);
		out[4] = in[8] && count == 15;
	}

	// A-D, UP, DOWN, CLR, /LOAD. Output order is QA-QD, /CO, /BO.
	template<int Maximum> void UpDownCounter(bool *in, bool *out, int *state, bool sample) {
		bool up = in[4], down = in[5];
		int clocks = up + 2 * down;
		int count = in[6] ? 0 : (!in[7] ? GetInputPortValue(in) : state[0]);
		if (sample) {
			if (!in[6] && in[7] && clocks == 3) {
				if (state[1] == 2)
					count = count == Maximum ? 0 : (count + 1) & 15;
				else if (state[1] == 1)
					count = count == 0 ? Maximum : count - 1;
			}
			state[0] = count;
			state[1] = clocks;
		}
		WriteBits(count, out, 4);
		out[4] = up || count != Maximum;
		out[5] = down || count != 0;
	}

	void Adder4(bool *in, bool *out, int *, bool) {
		WriteBits(GetInputPortValue(in) + GetInputPortValue(in + 4) + in[8], out, 5);
	}

	// A0-A3, B0-B3, cascade LT/EQ/GT. Outputs LT/EQ/GT.
	void Comparator85(bool *in, bool *out, int *, bool) {
		int a = GetInputPortValue(in), b = GetInputPortValue(in + 4);
		out[0] = a < b || (a == b && !in[9] && !in[10]);
		out[1] = a == b && in[9];
		out[2] = a > b || (a == b && !in[9] && !in[8]);
	}

	void Decoder138(bool *in, bool *out, int *, bool) {
		int address = in[0] + 2 * in[1] + 4 * in[2];
		bool enabled = in[3] && !in[4] && !in[5];
		for (int line = 0; line < 8; ++line)
			out[line] = !enabled || line != address;
	}

	void Mux151(bool *in, bool *out, int *, bool) {
		int address = in[0] + 2 * in[1] + 4 * in[2];
		out[0] = !in[3] && in[4 + address];
		out[1] = !out[0];
	}

	void Mux153(bool *in, bool *out, int *, bool) {
		int address = in[0] + 2 * in[1];
		out[0] = !in[2] && in[4 + address];
		out[1] = !in[3] && in[8 + address];
	}

	void Mux157(bool *in, bool *out, int *, bool) {
		for (int channel = 0; channel < 4; ++channel)
			out[channel] = !in[1] && in[2 + 2 * channel + in[0]];
	}

	// A-D, /LT, /RBI, /BI. /RBO shares the /BI pin and can only pull it low.
	template<bool ActiveLow> void DisplayDriver(bool *in, bool *out, int *, bool) {
		static const char *const glyphs[] = {
			"abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "cdefg", "abc",
			"abcdefg", "abcfg", "deg", "cdg", "bfg", "adfg", "defg", ""
		};
		int bcd = GetInputPortValue(in);
		bool rippleBlank = in[4] && !in[5] && bcd == 0;
		const char *glyph = !in[6] || rippleBlank ? "" : glyphs[in[4] ? bcd : 8];
		const char *end = glyph + std::char_traits<char>::length(glyph);
		for (int segment = 0; segment < 7; ++segment)
			out[segment] = (std::find(glyph, end, 'a' + segment) != end) != ActiveLow;
		out[7] = !rippleBlank;
	}
}

std::map<std::string, LogicGateInfo> LogicGate::gates = {
	{ "AND", { 2, 1, 0, LogicFunctions::AND } },
	{ "OR", { 2, 1, 0, LogicFunctions::OR } },
	{ "XOR", { 2, 1, 0, LogicFunctions::XOR } },
	{ "NOT", { 1, 1, 0, LogicFunctions::NOT } },
	{ "NAND", { 2, 1, 0, LogicFunctions::NAND } },
	{ "NOR", { 2, 1, 0, LogicFunctions::NOR } },
	{ "XNOR", { 2, 1, 0, LogicFunctions::XNOR } },
	{ "DTYPE", { 4, 2, 2, LogicFunctions::D_FLIP_FLOP } },
	{ "DCOUNTER", { 3, 11, 2, LogicFunctions::DCOUNTER } },
	{ "BRCOUNTER", { 2, 7, 2, LogicFunctions::BRCOUNTER } },
	{ "RS_FLIP_FLOP", { 2, 2, 1, LogicFunctions::RS_FLIP_FLOP } },
	{ "DISPDECODER", { 7, 7, 1, LogicFunctions::DISPDECODER } },
	{ "AND3", { 3, 1, 0, And3 } },
	{ "NAND3", { 3, 1, 0, Nand3 } },
	{ "NOR3", { 3, 1, 0, Nor3 } },
	{ "AND4", { 4, 1, 0, And4 } },
	{ "OR4", { 4, 1, 0, Or4 } },
	{ "LS74", { 4, 2, 2, TtlFlipFlop<false> } },
	{ "LS76", { 5, 2, 2, TtlFlipFlop<true> } },
	{ "LS93_STAGE", { 3, 1, 2, RippleStage } },
	{ "LS161", { 9, 5, 2, Counter161 } },
	{ "LS192", { 8, 6, 2, UpDownCounter<9> } },
	{ "LS193", { 8, 6, 2, UpDownCounter<15> } },
	{ "ADDER4", { 9, 5, 0, Adder4 } },
	{ "LS85", { 11, 3, 0, Comparator85 } },
	{ "LS138", { 6, 8, 0, Decoder138 } },
	{ "LS151", { 12, 2, 0, Mux151 } },
	{ "LS153", { 12, 2, 0, Mux153 } },
	{ "LS157", { 10, 4, 0, Mux157 } },
	{ "LS47", { 7, 8, 0, DisplayDriver<true> } },
	{ "LS48", { 7, 8, 0, DisplayDriver<false> } }

};

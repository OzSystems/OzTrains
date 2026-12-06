#include "Net/OzRailNetTypes.h"

namespace
{
	ERailReverser ReverserFromInt(int8 Value)
	{
		return Value > 0 ? ERailReverser::Forward : (Value < 0 ? ERailReverser::Reverse : ERailReverser::Neutral);
	}
}

FOzRailVehicleNetState FOzRailVehicleNetState::FromSim(const FRailVehicleState& State)
{
	FOzRailVehicleNetState Net;
	Net.Edge = State.Position.Edge;
	Net.Distance = State.Position.Distance;
	Net.Facing = State.Facing;
	Net.Speed = static_cast<float>(State.Speed);
	Net.Power = static_cast<float>(State.Controls.Power);
	Net.Brake = static_cast<float>(State.Controls.Brake);
	Net.bEmergency = State.Controls.bEmergency;
	Net.Reverser = static_cast<int8>(State.Controls.Reverser);
	return Net;
}

FRailVehicleState FOzRailVehicleNetState::ToSim() const
{
	FRailVehicleState State;
	State.Position.Edge = Edge;
	State.Position.Distance = Distance;
	State.Facing = Facing >= 0 ? 1 : -1;
	State.Speed = Speed;
	State.Controls.Power = Power;
	State.Controls.Brake = Brake;
	State.Controls.bEmergency = bEmergency;
	State.Controls.Reverser = ReverserFromInt(Reverser);
	return State;
}

FRailVehicleControls FOzRailControlRequest::ToSim() const
{
	FRailVehicleControls Controls;
	Controls.Power = Power;
	Controls.Brake = Brake;
	Controls.bEmergency = bEmergency;
	Controls.Reverser = ReverserFromInt(Reverser);
	return Controls;
}

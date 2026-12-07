#include "Vehicle/RailVehicle.h"

FRailVehicle::FRailVehicle(const FRailVehicleSpec& InSpec, const FRailVehicleState& InState)
	: Spec(InSpec)
	, State(InState)
{
}

void FRailVehicle::RequestControls(const FRailVehicleControls& Requested)
{
	FRailVehicleControls& Controls = State.Controls;
	Controls.Power = FMath::Clamp(Requested.Power, 0.0, 1.0);
	Controls.Brake = FMath::Clamp(Requested.Brake, 0.0, 1.0);
	Controls.bEmergency = Requested.bEmergency;
	Controls.bDoorsOpenLeft = Requested.bDoorsOpenLeft;
	Controls.bDoorsOpenRight = Requested.bDoorsOpenRight;

	if (FMath::Abs(State.Speed) < StandstillSpeed)
	{
		Controls.Reverser = Requested.Reverser;
	}
}

void FRailVehicle::Step(const FRailGraph& Graph, double DeltaSeconds)
{
	if (DeltaSeconds <= 0.0 || !Graph.IsValidEdge(State.Position.Edge))
	{
		return;
	}

	StepDoors(DeltaSeconds);
	const bool bDoorsClosed = State.AreDoorsClosed();

	const FRailVehicleControls& Controls = State.Controls;
	const double Speed = State.Speed;
	const double AbsSpeed = FMath::Abs(Speed);

	// Traction, along the vehicle's front axis. Cut by any brake demand, as a
	// real traction interlock would.
	double TractiveForce = 0.0;
	const bool bBraking = Controls.bEmergency || Controls.Brake > 0.0;
	const double Direction = static_cast<double>(static_cast<int8>(Controls.Reverser));
	if (!bBraking && bDoorsClosed && Direction != 0.0 && Controls.Power > 0.0 && Speed * Direction < Spec.MaxSpeedMps)
	{
		const double PowerLimitedForce = Spec.MaxPowerW / FMath::Max(AbsSpeed, 0.1);
		TractiveForce = Direction * Controls.Power * FMath::Min(Spec.MaxTractiveForceN, PowerLimitedForce);
	}

	double NewSpeed = Speed + (TractiveForce / Spec.MassKg) * DeltaSeconds;

	// Resistance and brakes only ever slow the vehicle towards a stand; they
	// never push it backwards.
	double Retardation = Controls.bEmergency ? Spec.EmergencyBrakeDecel : Controls.Brake * Spec.ServiceBrakeDecel;

	// Door interlock: with any door open the brake is held fully on.
	if (!bDoorsClosed)
	{
		Retardation = FMath::Max(Retardation, Spec.ServiceBrakeDecel);
	}
	if (AbsSpeed > 0.0)
	{
		Retardation += (Spec.DavisA + Spec.DavisB * AbsSpeed + Spec.DavisC * AbsSpeed * AbsSpeed) / Spec.MassKg;
	}

	const double SpeedLoss = Retardation * DeltaSeconds;
	if (NewSpeed > 0.0)
	{
		NewSpeed = FMath::Max(0.0, NewSpeed - SpeedLoss);
	}
	else if (NewSpeed < 0.0)
	{
		NewSpeed = FMath::Min(0.0, NewSpeed + SpeedLoss);
	}

	// Trapezoidal step: average speed over the step.
	double Metres = 0.5 * (Speed + NewSpeed) * DeltaSeconds;
	State.Speed = NewSpeed;

	// End of the line: the vehicle stops dead when its leading end reaches it, half its length ahead of its middle.
	if (Metres != 0.0)
	{
		const int8 Travel = static_cast<int8>(State.Facing * (Metres > 0.0 ? 1 : -1));
		const double HalfLength = 0.5 * Spec.LengthMetres;
		const double Room = Graph.DistanceToLineEnd(State.Position, Travel, FMath::Abs(Metres) + HalfLength + 1.0) - HalfLength;
		if (FMath::Abs(Metres) >= Room)
		{
			Metres = FMath::Sign(Metres) * FMath::Max(Room, 0.0);
			State.Speed = 0.0;
		}
	}
	if (Metres != 0.0 && !Graph.Move(State.Position, State.Facing, Metres))
	{
		State.Speed = 0.0;
	}
}

void FRailVehicle::StepDoors(double DeltaSeconds)
{
	const bool bAtStand = FMath::Abs(State.Speed) < StandstillSpeed;

	for (const ERailSide Side : { ERailSide::Left, ERailSide::Right })
	{
		double& Doors = Side == ERailSide::Left ? State.DoorsLeft : State.DoorsRight;

		// Opening needs a stand; doors already part open may finish opening.
		const bool bOpen = State.Controls.WantsDoorsOpen(Side) && (bAtStand || Doors > 0.0);
		const double Rate = bOpen ? 1.0 / FMath::Max(Spec.DoorOpenSeconds, 0.01) : -1.0 / FMath::Max(Spec.DoorCloseSeconds, 0.01);
		Doors = FMath::Clamp(Doors + Rate * DeltaSeconds, 0.0, 1.0);
	}
}

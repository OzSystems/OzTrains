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

	const FRailVehicleControls& Controls = State.Controls;
	const double Speed = State.Speed;
	const double AbsSpeed = FMath::Abs(Speed);

	// Traction, along the vehicle's front axis. Cut by any brake demand, as a
	// real traction interlock would.
	double TractiveForce = 0.0;
	const bool bBraking = Controls.bEmergency || Controls.Brake > 0.0;
	const double Direction = static_cast<double>(static_cast<int8>(Controls.Reverser));
	if (!bBraking && Direction != 0.0 && Controls.Power > 0.0 && Speed * Direction < Spec.MaxSpeedMps)
	{
		const double PowerLimitedForce = Spec.MaxPowerW / FMath::Max(AbsSpeed, 0.1);
		TractiveForce = Direction * Controls.Power * FMath::Min(Spec.MaxTractiveForceN, PowerLimitedForce);
	}

	double NewSpeed = Speed + (TractiveForce / Spec.MassKg) * DeltaSeconds;

	// Resistance and brakes only ever slow the vehicle towards a stand; they
	// never push it backwards.
	double Retardation = Controls.bEmergency ? Spec.EmergencyBrakeDecel : Controls.Brake * Spec.ServiceBrakeDecel;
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
	const double Metres = 0.5 * (Speed + NewSpeed) * DeltaSeconds;
	State.Speed = NewSpeed;

	if (Metres != 0.0 && !Graph.Move(State.Position, State.Facing, Metres))
	{
		// End of the line: the vehicle stops dead.
		State.Speed = 0.0;
	}
}

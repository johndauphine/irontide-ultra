#include "IrontideData.h"

#include "Dom/JsonObject.h"
#include "IrontideUltra.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** Read one file of SourceData. Returns null and logs an error if that fails. */
	TSharedPtr<FJsonObject> ReadFile(const TCHAR* Name)
	{
		const FString Path = FPaths::ProjectDir() / TEXT("SourceData") / Name;
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root))
		{
			UE_LOG(LogIrontide, Error, TEXT("Cannot read %s, using default values"), *Path);
			return nullptr;
		}
		return Root;
	}

	/** Follow a path such as "WEAPONS.carbine". Returns null and logs an error if a step is missing. */
	const FJsonObject* Find(const TSharedPtr<FJsonObject>& Root, const TCHAR* Path)
	{
		TArray<FString> Steps;
		FString(Path).ParseIntoArray(Steps, TEXT("."));
		const FJsonObject* At = Root.Get();
		for (const FString& Step : Steps)
		{
			const TSharedPtr<FJsonObject>* Next = nullptr;
			if (!At || !At->TryGetObjectField(Step, Next))
			{
				UE_LOG(LogIrontide, Error, TEXT("SourceData has no \"%s\""), Path);
				return nullptr;
			}
			At = Next->Get();
		}
		return At;
	}

	/** Read a number into a value, times a unit factor. */
	template <typename T>
	void Read(const FJsonObject& From, const TCHAR* Name, T& Value, double Factor = 1)
	{
		double Number = 0;
		if (From.TryGetNumberField(FStringView(Name), Number))
		{
			Value = static_cast<T>(Number * Factor);
		}
		else
		{
			UE_LOG(LogIrontide, Warning, TEXT("SourceData has no number \"%s\", using the default"), Name);
		}
	}

	/** Read a list of two numbers. */
	void ReadPair(const FJsonObject& From, const TCHAR* Name, FVector2f& Value, float Factor = 1)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (From.TryGetArrayField(FStringView(Name), List) && List->Num() == 2)
		{
			Value = FVector2f((*List)[0]->AsNumber(), (*List)[1]->AsNumber()) * Factor;
		}
		else
		{
			UE_LOG(LogIrontide, Warning, TEXT("SourceData has no pair \"%s\", using the default"), Name);
		}
	}

	/** Read a list of three numbers. Returns false and keeps the value if it is missing. */
	bool ReadTriple(const FJsonObject& From, const TCHAR* Name, FVector& Value)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!From.TryGetArrayField(FStringView(Name), List) || List->Num() != 3)
		{
			UE_LOG(LogIrontide, Warning, TEXT("SourceData has no triple \"%s\", using the default"), Name);
			return false;
		}
		Value = FVector((*List)[0]->AsNumber(), (*List)[1]->AsNumber(), (*List)[2]->AsNumber());
		return true;
	}

	/** Read a list of pairs. */
	void ReadPairs(const FJsonObject& From, const TCHAR* Name, TArray<FVector2f>& Values, const FVector2f& Factor)
	{
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!From.TryGetArrayField(FStringView(Name), List))
		{
			UE_LOG(LogIrontide, Warning, TEXT("SourceData has no list \"%s\""), Name);
			return;
		}
		Values.Reset();
		for (const TSharedPtr<FJsonValue>& Entry : *List)
		{
			const TArray<TSharedPtr<FJsonValue>>& Pair = Entry->AsArray();
			if (Pair.Num() == 2)
			{
				Values.Add(FVector2f(Pair[0]->AsNumber(), Pair[1]->AsNumber()) * Factor);
			}
		}
	}
}

float FGunStats::DamageAt(float Distance) const
{
	if (Falloff.IsEmpty())
	{
		return Damage;
	}
	for (int32 Index = 1; Index < Falloff.Num(); ++Index)
	{
		const FVector2f& Near = Falloff[Index - 1];
		const FVector2f& Far = Falloff[Index];
		if (Distance <= Far.X)
		{
			return Damage * FMath::GetMappedRangeValueClamped(FVector2f(Near.X, Far.X), FVector2f(Near.Y, Far.Y), Distance);
		}
	}
	return Damage * Falloff.Last().Y;
}

void UIrontideData::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (const TSharedPtr<FJsonObject> Weapons = ReadFile(TEXT("weapons.json")))
	{
		if (const FJsonObject* Gun = Find(Weapons, TEXT("WEAPONS.carbine")))
		{
			LoadGun(*Gun);
		}
	}
	if (const TSharedPtr<FJsonObject> Movement = ReadFile(TEXT("movement.json")))
	{
		LoadPlayer(*Movement);
	}
	if (const TSharedPtr<FJsonObject> Enemies = ReadFile(TEXT("enemies.json")))
	{
		if (const FJsonObject* Soldier = Find(Enemies, TEXT("TYPES.rifleman")))
		{
			LoadSoldier(*Soldier);
		}
		if (const FJsonObject* Bones = Find(Enemies, TEXT("BONE_DAMAGE")))
		{
			Read(*Bones, TEXT("head"), HeadDamage);
		}
	}
	if (const TSharedPtr<FJsonObject> Mission = ReadFile(TEXT("mission.json")))
	{
		LoadWaves(*Mission);
	}
	UE_LOG(LogIrontide, Log, TEXT("Gameplay numbers ready: %s, %d waves"), *Carbine.Name, YardWaves.Num());
}

void UIrontideData::LoadGun(const FJsonObject& Gun)
{
	Gun.TryGetStringField(TEXTVIEW("name"), Carbine.Name);
	Read(Gun, TEXT("rpm"), Carbine.RoundsPerMinute);
	Read(Gun, TEXT("magazine"), Carbine.Magazine);
	Read(Gun, TEXT("reserve"), Carbine.Reserve);
	Read(Gun, TEXT("damage"), Carbine.Damage);
	Read(Gun, TEXT("headshot"), Carbine.Headshot);
	Read(Gun, TEXT("range"), Carbine.Range, MetresToUnits);
	Read(Gun, TEXT("zoom"), Carbine.Zoom);
	Read(Gun, TEXT("mobility"), Carbine.Mobility);
	Read(Gun, TEXT("viewFov"), Carbine.ViewZoom);
	ReadPairs(Gun, TEXT("falloff"), Carbine.Falloff, FVector2f(MetresToUnits, 1));

	const TSharedPtr<FJsonObject>* Part = nullptr;
	if (Gun.TryGetObjectField(TEXTVIEW("spread"), Part))
	{
		const FJsonObject& Spread = **Part;
		Read(Spread, TEXT("hip"), Carbine.SpreadHip);
		Read(Spread, TEXT("ads"), Carbine.SpreadAds);
		Read(Spread, TEXT("move"), Carbine.SpreadMove);
		Read(Spread, TEXT("jump"), Carbine.SpreadJump);
		Read(Spread, TEXT("crouch"), Carbine.SpreadCrouch);
		Read(Spread, TEXT("bloom"), Carbine.Bloom);
		Read(Spread, TEXT("bloomAds"), Carbine.BloomAds);
		Read(Spread, TEXT("bloomMax"), Carbine.BloomMax);
		Read(Spread, TEXT("recover"), Carbine.BloomRecover);
	}
	if (Gun.TryGetObjectField(TEXTVIEW("recoil"), Part))
	{
		ReadPairs(**Part, TEXT("pattern"), Carbine.Recoil, FVector2f(1, 1));
		Read(**Part, TEXT("loop"), Carbine.RecoilLoop);
	}
	if (Gun.TryGetObjectField(TEXTVIEW("timing"), Part))
	{
		Read(**Part, TEXT("ads"), Carbine.AdsSeconds);
		Read(**Part, TEXT("reload"), Carbine.ReloadSeconds);
		Read(**Part, TEXT("reloadEmpty"), Carbine.ReloadEmptySeconds);
	}

	// The browser game has -Z forward, X right and Y up, so a turn to the left and a tilt to the left are positive there.
	FVector At;
	if (Gun.TryGetObjectField(TEXTVIEW("hip"), Part))
	{
		if (ReadTriple(**Part, TEXT("position"), At))
		{
			Carbine.HipOffset = FVector(-At.Z, At.X, At.Y) * MetresToUnits;
		}
		if (ReadTriple(**Part, TEXT("rotation"), At))
		{
			Carbine.HipTurn = FRotator(At.X, -At.Y, -At.Z);
		}
	}
	if (Gun.TryGetObjectField(TEXTVIEW("sight"), Part))
	{
		double Height = 0;
		double Along = 0;
		double Distance = 0;
		Read(**Part, TEXT("y"), Height);
		Read(**Part, TEXT("z"), Along);
		Read(**Part, TEXT("distance"), Distance);
		Carbine.AimOffset = FVector(Distance + Along, 0, -Height) * MetresToUnits;
	}
	if (ReadTriple(Gun, TEXT("muzzle"), At))
	{
		Carbine.Muzzle = FVector(-At.Z, At.X, At.Y) * MetresToUnits;
	}
	if (ReadTriple(Gun, TEXT("boltTravel"), At))
	{
		Carbine.BoltTravel = At.Z * MetresToUnits;
	}
	if (Gun.TryGetObjectField(TEXTVIEW("recoil"), Part))
	{
		Read(**Part, TEXT("adsKick"), Carbine.KickAds);
		const TSharedPtr<FJsonObject>* Kick = nullptr;
		if ((*Part)->TryGetObjectField(TEXTVIEW("kick"), Kick))
		{
			Read(**Kick, TEXT("back"), Carbine.KickBack, MetresToUnits);
			Read(**Kick, TEXT("pitch"), Carbine.KickPitch);
			Read(**Kick, TEXT("roll"), Carbine.KickRoll);
		}
	}
}

void UIrontideData::LoadPlayer(const FJsonObject& Movement)
{
	const TSharedPtr<FJsonObject>* Move = nullptr;
	const TSharedPtr<FJsonObject>* Part = nullptr;
	if (Movement.TryGetObjectField(TEXTVIEW("MOVE"), Move))
	{
		Read(**Move, TEXT("radius"), Player.Radius, MetresToUnits);
		Read(**Move, TEXT("ads"), Player.AdsFactor);
		Read(**Move, TEXT("accelerate"), Player.Accelerate, MetresToUnits);
		Read(**Move, TEXT("brake"), Player.Brake, MetresToUnits);
		Read(**Move, TEXT("jumpHeight"), Player.JumpHeight, MetresToUnits);
		if ((*Move)->TryGetObjectField(TEXTVIEW("speed"), Part))
		{
			Read(**Part, TEXT("walk"), Player.Walk, MetresToUnits);
			Read(**Part, TEXT("sprint"), Player.Sprint, MetresToUnits);
			Read(**Part, TEXT("crouch"), Player.Crouch, MetresToUnits);
		}
		if ((*Move)->TryGetObjectField(TEXTVIEW("height"), Part))
		{
			Read(**Part, TEXT("stand"), Player.Height, MetresToUnits);
			Read(**Part, TEXT("crouch"), Player.CrouchHeight, MetresToUnits);
		}
		if ((*Move)->TryGetObjectField(TEXTVIEW("eye"), Part))
		{
			Read(**Part, TEXT("stand"), Player.Eye, MetresToUnits);
			Read(**Part, TEXT("crouch"), Player.CrouchEye, MetresToUnits);
		}
	}
	if (Movement.TryGetObjectField(TEXTVIEW("HEALTH"), Part))
	{
		Read(**Part, TEXT("max"), Player.Health);
		Read(**Part, TEXT("regenDelay"), Player.RegenDelay);
		Read(**Part, TEXT("regenRate"), Player.RegenRate);
	}
}

void UIrontideData::LoadSoldier(const FJsonObject& Soldier)
{
	Read(Soldier, TEXT("health"), Rifleman.Health);
	Read(Soldier, TEXT("armour"), Rifleman.Armour);
	Read(Soldier, TEXT("damage"), Rifleman.Damage);
	Read(Soldier, TEXT("rpm"), Rifleman.RoundsPerMinute);
	FVector2f Burst(Rifleman.Burst.X, Rifleman.Burst.Y);
	ReadPair(Soldier, TEXT("burst"), Burst);
	Rifleman.Burst = FIntPoint(FMath::RoundToInt(Burst.X), FMath::RoundToInt(Burst.Y));
	ReadPair(Soldier, TEXT("pause"), Rifleman.Pause);
	ReadPair(Soldier, TEXT("spread"), Rifleman.Spread);
	ReadPair(Soldier, TEXT("range"), Rifleman.Range, MetresToUnits);
	const TSharedPtr<FJsonObject>* Speed = nullptr;
	if (Soldier.TryGetObjectField(TEXTVIEW("speed"), Speed))
	{
		Read(**Speed, TEXT("combat"), Rifleman.CombatSpeed, MetresToUnits);
		Read(**Speed, TEXT("sprint"), Rifleman.SprintSpeed, MetresToUnits);
	}
}

void UIrontideData::LoadWaves(const FJsonObject& Mission)
{
	const TArray<TSharedPtr<FJsonValue>>* Phases = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Waves = nullptr;
	if (!Mission.TryGetArrayField(TEXTVIEW("PHASES"), Phases) || Phases->IsEmpty() || !(*Phases)[0]->AsObject()->TryGetArrayField(TEXTVIEW("waves"), Waves))
	{
		UE_LOG(LogIrontide, Error, TEXT("The mission has no waves in its first phase"));
		return;
	}
	for (const TSharedPtr<FJsonValue>& Wave : *Waves)
	{
		int32 Count = 0;
		Read(*Wave->AsObject(), TEXT("count"), Count);
		YardWaves.Add(Count);
	}
}

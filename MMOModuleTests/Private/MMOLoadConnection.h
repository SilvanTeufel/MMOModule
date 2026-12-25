// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetConnection.h"
#include "MMOLoadConnection.generated.h"

/**
 * Connection of a load test bot (MMO.Load.Start). The engine's simulated connection acknowledges internally,
 * which makes the server serialize the way it does for replays: property names in every bunch, nothing shared
 * between connections. That costs a multiple of what a player costs. This one answers each frame with a small
 * packet that acknowledges what was sent, as a real client does, so the server takes the normal path.
 */
UCLASS(transient)
class UMMOLoadConnection : public USimulatedClientNetConnection
{
	GENERATED_BODY()

public:
	UMMOLoadConnection(const FObjectInitializer& ObjectInitializer)
		: Super(ObjectInitializer)
	{
		SetInternalAck(false);
		SetUnlimitedBunchSizeAllowed(false);
	}

	virtual void LowLevelSend(void* Data, int32 CountBits, FOutPacketTraits& Traits) override
	{
		// Layout of FNetPacketNotify::WriteHeader (not exported): 14 bits sequence, 14 bits ack, 4 bits word count.
		if (CountBits >= 32)
		{
			uint32 Packed = 0;
			FMemory::Memcpy(&Packed, Data, sizeof(Packed));
			LastReceived = (Packed >> 18) & 0x3FFF;
		}
	}

	virtual void Tick(float DeltaSeconds) override
	{
		if (GetConnectionState() == USOCK_Open)
		{
			FBitWriter Writer(256 * 8, true);
			uint32 Packed = (NextOut << 18) | (LastReceived << 4) | 7u; // eight history words
			Writer << Packed;
			uint32 AllReceived = 0xFFFFFFFFu;
			for (int32 i = 0; i < 8; ++i) { Writer << AllReceived; }
			uint16 HistorySeq = static_cast<uint16>(LastReceived);
			Writer << HistorySeq;
			NextOut = (NextOut + 1) & 0x3FFF;
			Writer.WriteBit(0); // no packet info
			Writer.WriteBit(1); // end of packet
			ReceivedRawPacket(Writer.GetData(), Writer.GetNumBytes());
		}
		Super::Tick(DeltaSeconds);
	}

	/** The server does not send before a client has spoken on the control channel. */
	void PretendHandshake()
	{
		// Without a control channel the engine takes the raised counter for a closed connection.
		CreateChannelByName(NAME_Control, EChannelCreateFlags::OpenedLocally, 0);
		InReliable[0] = InitInReliable + 1;
	}

private:
	uint32 LastReceived = 0x3FFF; // "nothing yet", one before the first packet
	uint32 NextOut = 0;
};

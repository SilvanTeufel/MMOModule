// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include <type_traits>

/** Translated text for the canvas, which draws strings. Placeholders are {0}, {1} and so on. */
namespace MMOText
{
	inline FText Argument(const TCHAR* Value) { return FText::FromString(Value); }
	inline FText Argument(const FString& Value) { return FText::FromString(Value); }
	inline FText Argument(const FText& Value) { return Value; }
	template <typename T, typename = std::enable_if_t<std::is_integral_v<T>>>
	FText Argument(T Value) { return FText::FromString(LexToString(Value)); }

	inline FString Say(const FText& Text) { return Text.ToString(); }

	template <typename First, typename... Rest>
	FString Say(const FText& Format, const First& Argument0, const Rest&... Others)
	{
		FFormatOrderedArguments Arguments;
		Arguments.Reserve(1 + sizeof...(Others));
		Arguments.Add(Argument(Argument0));
		(Arguments.Add(Argument(Others)), ...);
		return FText::Format(Format, Arguments).ToString();
	}
}

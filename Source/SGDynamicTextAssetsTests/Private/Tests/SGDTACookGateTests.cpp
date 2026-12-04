// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Utilities/SGDTACookUtils.h"

/**
 * Test: every process type, cook type and DLC combination gets the expected decision and a non-empty reason,
 * including the values ICookInfo never reports, which keep the previous behavior and run
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookGate_DecisionMatrix_MatchesExpected,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.AutomaticCookGate.DecisionMatrix_MatchesExpected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookGate_DecisionMatrix_MatchesExpected::RunTest(const FString& Parameters)
{
	using UE::Cook::EProcessType;
	using UE::Cook::ECookType;
	using UE::Cook::ECookingDLC;

	struct FGateCase
	{
		const TCHAR* CaseName;
		EProcessType ProcessType;
		ECookType CookType;
		ECookingDLC CookingDLC;
		bool bExpectedRun;
		const TCHAR* ExpectedReasonFragment1;
		const TCHAR* ExpectedReasonFragment2;
	};

	const FGateCase gateCases[] =
	{
		// Every combination ICookInfo reports: workers and DLC cooks skip, everything else runs
		{ TEXT("SingleProcess_ByTheBook_NoDLC"), EProcessType::SingleProcess, ECookType::ByTheBook, ECookingDLC::No, true, TEXT("by-the-book cook"), TEXT("single process") },
		{ TEXT("SingleProcess_ByTheBook_DLC"), EProcessType::SingleProcess, ECookType::ByTheBook, ECookingDLC::Yes, false, nullptr, nullptr },
		{ TEXT("SingleProcess_OnTheFly_NoDLC"), EProcessType::SingleProcess, ECookType::OnTheFly, ECookingDLC::No, true, TEXT("cook-on-the-fly session"), TEXT("single process") },
		{ TEXT("SingleProcess_OnTheFly_DLC"), EProcessType::SingleProcess, ECookType::OnTheFly, ECookingDLC::Yes, false, nullptr, nullptr },
		{ TEXT("Director_ByTheBook_NoDLC"), EProcessType::Director, ECookType::ByTheBook, ECookingDLC::No, true, TEXT("by-the-book cook"), TEXT("MPCook director") },
		{ TEXT("Director_ByTheBook_DLC"), EProcessType::Director, ECookType::ByTheBook, ECookingDLC::Yes, false, nullptr, nullptr },
		{ TEXT("Director_OnTheFly_NoDLC"), EProcessType::Director, ECookType::OnTheFly, ECookingDLC::No, true, nullptr, nullptr },
		{ TEXT("Director_OnTheFly_DLC"), EProcessType::Director, ECookType::OnTheFly, ECookingDLC::Yes, false, nullptr, nullptr },
		{ TEXT("Worker_ByTheBook_NoDLC"), EProcessType::Worker, ECookType::ByTheBook, ECookingDLC::No, false, nullptr, nullptr },
		{ TEXT("Worker_ByTheBook_DLC"), EProcessType::Worker, ECookType::ByTheBook, ECookingDLC::Yes, false, nullptr, nullptr },
		{ TEXT("Worker_OnTheFly_NoDLC"), EProcessType::Worker, ECookType::OnTheFly, ECookingDLC::No, false, nullptr, nullptr },
		{ TEXT("Worker_OnTheFly_DLC"), EProcessType::Worker, ECookType::OnTheFly, ECookingDLC::Yes, false, nullptr, nullptr },

		// Values ICookInfo never reports keep the previous behavior and run
		{ TEXT("AllMPCook_ByTheBook_NoDLC"), EProcessType::AllMPCook, ECookType::ByTheBook, ECookingDLC::No, true, nullptr, nullptr },
		{ TEXT("SingleProcess_UnknownCook_NoDLC"), EProcessType::SingleProcess, ECookType::Unknown, ECookingDLC::No, true, nullptr, nullptr },
		{ TEXT("SingleProcess_ByTheBook_UnknownDLC"), EProcessType::SingleProcess, ECookType::ByTheBook, ECookingDLC::Unknown, true, nullptr, nullptr }
	};

	for (const FGateCase& gateCase : gateCases)
	{
		FString reason;
		const bool bShouldRun = FSGDynamicTextAssetCookUtils::ShouldRunAutomaticCook(
			gateCase.ProcessType, gateCase.CookType, gateCase.CookingDLC, reason);

		TestEqual(FString::Printf(TEXT("%s should produce the expected run decision"), gateCase.CaseName),
			bShouldRun, gateCase.bExpectedRun);
		TestFalse(FString::Printf(TEXT("%s should return a reason"), gateCase.CaseName), reason.IsEmpty());
		if (gateCase.ExpectedReasonFragment1)
		{
			TestTrue(FString::Printf(TEXT("%s reason should identify '%s'"), gateCase.CaseName,
				gateCase.ExpectedReasonFragment1), reason.Contains(gateCase.ExpectedReasonFragment1));
		}
		if (gateCase.ExpectedReasonFragment2)
		{
			TestTrue(FString::Printf(TEXT("%s reason should identify '%s'"), gateCase.CaseName,
				gateCase.ExpectedReasonFragment2), reason.Contains(gateCase.ExpectedReasonFragment2));
		}
	}

	return true;
}

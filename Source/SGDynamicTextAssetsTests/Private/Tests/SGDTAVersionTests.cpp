// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Core/SGDynamicTextAssetVersion.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetVersion_Construction_ComponentValues,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Version.Construction.ComponentValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetVersion_Construction_ComponentValues::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetVersion defaultVersion;
	TestEqual(TEXT("Default: Major"), defaultVersion.Major, 1);
	TestEqual(TEXT("Default: Minor"), defaultVersion.Minor, 0);
	TestEqual(TEXT("Default: Patch"), defaultVersion.Patch, 0);

	const FSGDynamicTextAssetVersion positiveVersion(2, 5, 10);
	TestEqual(TEXT("(2, 5, 10): Major"), positiveVersion.Major, 2);
	TestEqual(TEXT("(2, 5, 10): Minor"), positiveVersion.Minor, 5);
	TestEqual(TEXT("(2, 5, 10): Patch"), positiveVersion.Patch, 10);

	const FSGDynamicTextAssetVersion negativeVersion(-5, -10, -20);
	TestEqual(TEXT("(-5, -10, -20): clamped Major"), negativeVersion.Major, 1);
	TestEqual(TEXT("(-5, -10, -20): clamped Minor"), negativeVersion.Minor, 0);
	TestEqual(TEXT("(-5, -10, -20): clamped Patch"), negativeVersion.Patch, 0);

	return true;
}

/**
 * Test: ToString formats as "Major.Minor.Patch"
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetVersion_ToString_FormatsCorrectly,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Version.ToString",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetVersion_ToString_FormatsCorrectly::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetVersion version(1, 2, 3);

	TestEqual(TEXT("ToString should format as Major.Minor.Patch"), version.ToString(), TEXT("1.2.3"));

	FSGDynamicTextAssetVersion largeVersion(10, 25, 100);
	TestEqual(TEXT("Large version ToString"), largeVersion.ToString(), TEXT("10.25.100"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetVersion_ParseFromString_ComponentValues,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Version.ParseFromString.ComponentValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetVersion_ParseFromString_ComponentValues::RunTest(const FString& Parameters)
{
	struct FParseCase
	{
		const TCHAR* Input;
		int32 ExpectedMajor;
		int32 ExpectedMinor;
		int32 ExpectedPatch;
	};
	const FParseCase cases[] = {
		{ TEXT("1.2.3"), 1, 2, 3 },
		{ TEXT("10.25.100"), 10, 25, 100 },
		{ TEXT(""), 1, 0, 0 },
		{ TEXT("abc"), 0, 0, 0 },
		{ TEXT("1.2"), 1, 2, 0 }
	};
	for (const FParseCase& parseCase : cases)
	{
		const FSGDynamicTextAssetVersion parsed = FSGDynamicTextAssetVersion::ParseFromString(parseCase.Input);
		TestEqual(FString::Printf(TEXT("'%s': Major"), parseCase.Input), parsed.Major, parseCase.ExpectedMajor);
		TestEqual(FString::Printf(TEXT("'%s': Minor"), parseCase.Input), parsed.Minor, parseCase.ExpectedMinor);
		TestEqual(FString::Printf(TEXT("'%s': Patch"), parseCase.Input), parsed.Patch, parseCase.ExpectedPatch);
	}

	return true;
}

/**
 * Test: Equality operators (==, !=)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetVersion_EqualityOperators,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Version.EqualityOperators",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetVersion_EqualityOperators::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetVersion v1(1, 2, 3);
	FSGDynamicTextAssetVersion v2(1, 2, 3);
	FSGDynamicTextAssetVersion v3(1, 2, 4);
	FSGDynamicTextAssetVersion v4(2, 2, 3);

	TestTrue(TEXT("Same versions should be equal"), v1 == v2);
	TestFalse(TEXT("Same versions should not be unequal"), v1 != v2);

	TestFalse(TEXT("Different patch should not be equal"), v1 == v3);
	TestTrue(TEXT("Different patch should be unequal"), v1 != v3);

	TestFalse(TEXT("Different major should not be equal"), v1 == v4);
	TestTrue(TEXT("Different major should be unequal"), v1 != v4);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetVersion_OrderingOperators_CompareComponents,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Version.OrderingOperators",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetVersion_OrderingOperators_CompareComponents::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetVersion baseVersion(1, 0, 0);
	const FSGDynamicTextAssetVersion sameVersion(1, 0, 0);
	const FSGDynamicTextAssetVersion patchUpdate(1, 0, 1);
	const FSGDynamicTextAssetVersion minorUpdate(1, 1, 0);
	const FSGDynamicTextAssetVersion majorUpdate(2, 0, 0);

	TestFalse(TEXT("1.0.0 < 1.0.0"), baseVersion < sameVersion);
	TestFalse(TEXT("1.0.0 > 1.0.0"), baseVersion > sameVersion);
	TestTrue(TEXT("1.0.0 <= 1.0.0"), baseVersion <= sameVersion);
	TestTrue(TEXT("1.0.0 >= 1.0.0"), baseVersion >= sameVersion);

	TestTrue(TEXT("1.0.0 < 1.0.1"), baseVersion < patchUpdate);
	TestFalse(TEXT("1.0.1 < 1.0.0"), patchUpdate < baseVersion);
	TestTrue(TEXT("1.0.1 > 1.0.0"), patchUpdate > baseVersion);
	TestFalse(TEXT("1.0.0 > 1.0.1"), baseVersion > patchUpdate);
	TestTrue(TEXT("1.0.0 <= 1.0.1"), baseVersion <= patchUpdate);
	TestFalse(TEXT("1.0.1 <= 1.0.0"), patchUpdate <= baseVersion);
	TestTrue(TEXT("1.0.1 >= 1.0.0"), patchUpdate >= baseVersion);
	TestFalse(TEXT("1.0.0 >= 1.0.1"), baseVersion >= patchUpdate);

	TestTrue(TEXT("1.0.0 < 1.1.0"), baseVersion < minorUpdate);
	TestFalse(TEXT("1.1.0 < 1.0.0"), minorUpdate < baseVersion);
	TestTrue(TEXT("1.0.0 < 2.0.0"), baseVersion < majorUpdate);
	TestFalse(TEXT("2.0.0 < 1.0.0"), majorUpdate < baseVersion);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetVersion_IsCompatibleWith_ByMajor,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.Version.IsCompatibleWith.ByMajor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetVersion_IsCompatibleWith_ByMajor::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetVersion baseVersion(1, 0, 0);
	const FSGDynamicTextAssetVersion minorUpdate(1, 5, 10);
	const FSGDynamicTextAssetVersion largeMinorUpdate(1, 99, 99);
	TestTrue(TEXT("1.0.0 compatible with 1.5.10"), baseVersion.IsCompatibleWith(minorUpdate));
	TestTrue(TEXT("1.5.10 compatible with 1.0.0"), minorUpdate.IsCompatibleWith(baseVersion));
	TestTrue(TEXT("1.0.0 compatible with 1.99.99"), baseVersion.IsCompatibleWith(largeMinorUpdate));
	TestTrue(TEXT("Version compatible with itself"), baseVersion.IsCompatibleWith(baseVersion));

	const FSGDynamicTextAssetVersion majorUpdate(2, 0, 0);
	const FSGDynamicTextAssetVersion laterMajor(3, 5, 10);
	TestFalse(TEXT("1.0.0 not compatible with 2.0.0"), baseVersion.IsCompatibleWith(majorUpdate));
	TestFalse(TEXT("2.0.0 not compatible with 1.0.0"), majorUpdate.IsCompatibleWith(baseVersion));
	TestFalse(TEXT("1.0.0 not compatible with 3.5.10"), baseVersion.IsCompatibleWith(laterMajor));

	return true;
}

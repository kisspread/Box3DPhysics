using UnrealBuildTool;
using System.IO;

public class Box3DPhysics : ModuleRules
{
	public Box3DPhysics(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Box3D is a pure C17 library. Sources are vendored under Private/box3d and
		// picked up automatically by UBT.
		CStandard = CStandardVersion.C17;
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"PhysicsCore",
			"Chaos",
			"ChaosCore",
			"ProceduralMeshComponent"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
		});

		// Public headers of the vendored box3d library
		string Box3DIncludeDir = Path.Combine(ModuleDirectory, "..", "..", "ThirdParty", "box3d", "include");
		PublicIncludePaths.Add(Box3DIncludeDir);

		// Internal headers of box3d (allocator, solver internals, ...)
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "Private", "box3d"));

		// box3d compiles as static code inside this module (no BOX3D_DLL / box3d_EXPORTS)
		bWarningsAsErrors = false;

		// Determinism (per Erin Catto's own UE setup): the solver must not let the
		// compiler reorder or contract FP. MSVC defaults to /fp:fast.
		FPSemantics = FPSemanticsMode.Precise;

		// Enable box3d internal asserts in development builds.
		if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		{
			PrivateDefinitions.Add("B3_ENABLE_ASSERT=1");
		}
	}
}

// Editor-only console commands for the tree table (DT_Tree).
//
// DT_Tree uses the Blueprint struct S_Tree, whose columns can only be added through the struct editor. Its
// "Add Variable" button cannot be driven by the editor automation, so this command adds the column the same way
// the button does (FStructureEditorUtils), and every DataTable using the struct is updated by the editor.

#if WITH_EDITOR

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Engine/DataTable.h"
#include "StructUtils/UserDefinedStruct.h"
#include "EdGraphSchema_K2.h"
#include "Kismet2/StructureEditorUtils.h"
#include "UserDefinedStructure/UserDefinedStructEditorData.h"
#include "TOLCutTraceComponent.h"

namespace
{
	const TCHAR* const DensityColumn=TEXT("Density Kg M3");

	FString Normalized(const FString& Name) { return Name.ToLower().Replace(TEXT(" "),TEXT("")); }

	// Adds a Float column (Blueprint "Float" = double) to a Blueprint row struct. Returns false when it exists or failed.
	bool AddFloatColumn(UUserDefinedStruct* Struct, const FString& Name, double DefaultValue, const FString& Tooltip)
	{
		for (const FStructVariableDescription& Var : FStructureEditorUtils::GetVarDesc(Struct))
			if (Normalized(Var.FriendlyName)==Normalized(Name))
			{
				UE_LOG(LogTemp, Display, TEXT("TOL.AddTreeDensityColumn: %s already has column \"%s\"."),*Struct->GetName(),*Var.FriendlyName);
				return false;
			}
		TSet<FGuid> Before;
		for (const FStructVariableDescription& Var : FStructureEditorUtils::GetVarDesc(Struct)) Before.Add(Var.VarGuid);
		FEdGraphPinType Type;
		Type.PinCategory=UEdGraphSchema_K2::PC_Real;
		Type.PinSubCategory=UEdGraphSchema_K2::PC_Double;
		if (!FStructureEditorUtils::AddVariable(Struct,Type))
		{
			UE_LOG(LogTemp, Error, TEXT("TOL.AddTreeDensityColumn: adding a column to %s failed."),*Struct->GetName());
			return false;
		}
		FGuid Added;
		for (const FStructVariableDescription& Var : FStructureEditorUtils::GetVarDesc(Struct))
			if (!Before.Contains(Var.VarGuid)) Added=Var.VarGuid;
		if (!Added.IsValid()) return false;
		FStructureEditorUtils::RenameVariable(Struct,Added,Name);
		FStructureEditorUtils::ChangeVariableDefaultValue(Struct,Added,FString::SanitizeFloat(DefaultValue));
		FStructureEditorUtils::ChangeVariableTooltip(Struct,Added,Tooltip);
		Struct->MarkPackageDirty();
		return true;
	}
}

static FAutoConsoleCommand GTOLAddTreeDensityColumnCommand(
	TEXT("TOL.AddTreeDensityColumn"),
	TEXT("Adds the Float column \"Density Kg M3\" (wood density, cut piece mass = volume x density) to DT_Tree's row struct. ")
	TEXT("Optional argument: default value for all rows (350). Save S_Tree and DT_Tree afterwards."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UDataTable* Table=GetDefault<UTOLCutTraceComponent>()->GetTreeTable();
		UUserDefinedStruct* Struct=Table ? Cast<UUserDefinedStruct>(const_cast<UScriptStruct*>(Table->GetRowStruct())) : nullptr;
		if (!Struct)
		{
			UE_LOG(LogTemp, Error, TEXT("TOL.AddTreeDensityColumn: tree table %s has no Blueprint row struct (C++ FTOLTreeRow already has DensityKgM3)."),
				*GetNameSafe(Table));
			return;
		}
		const double Default=Args.Num()>0 && FCString::Atod(*Args[0])>0 ? FCString::Atod(*Args[0]) : 350.0;
		if (!AddFloatColumn(Struct,DensityColumn,Default,
			TEXT("Wood density in kg/m3. Mass of a cut piece = its volume x this value. Grabbing: 50 kg per player.")))
			return;
		// Rows keep the struct default only for new rows; existing rows get the value explicitly.
		const FProperty* Column=nullptr;
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
			if (Normalized(It->GetAuthoredName())==Normalized(DensityColumn)) Column=*It;
		if (const FNumericProperty* Numeric=CastField<FNumericProperty>(Column))
		{
			Table->Modify();
			for (const TPair<FName,uint8*>& Pair : Table->GetRowMap())
				Numeric->SetFloatingPointPropertyValue(Numeric->ContainerPtrToValuePtr<void>(Pair.Value),Default);
			Table->MarkPackageDirty();
		}
		UE_LOG(LogTemp, Display, TEXT("TOL.AddTreeDensityColumn: added \"%s\" to %s (%s), %d row(s) set to %.0f. Save both assets."),
			DensityColumn,*Struct->GetName(),*Table->GetName(),Table->GetRowMap().Num(),Default);
	}));

#endif

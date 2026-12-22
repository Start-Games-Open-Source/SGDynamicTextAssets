// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FPropertyPath;
class IDetailTreeNode;
class IPropertyRowGenerator;
class ITableRow;
class STableViewBase;
template<typename ItemType> class STreeView;

/**
 * Displays the common properties of the matrix targets. The toolkit owns the columns;
 * locking this tree only suspends changes to the objects its property editors address.
 */
class SSGDTAPropertyMatrixPinTree : public SCompoundWidget
{
public:
    /** Queries the current column state using the full path from the property handle. */
    DECLARE_DELEGATE_RetVal_OneParam(bool, FIsPinned, const TSharedRef<FPropertyPath>&);

    /** Requests a column change without modifying the property value. */
    DECLARE_DELEGATE_OneParam(FTogglePin, const TSharedRef<FPropertyPath>&);

    SLATE_BEGIN_ARGS(SSGDTAPropertyMatrixPinTree)
    { }
        SLATE_EVENT(FIsPinned, IsPinned)
        SLATE_EVENT(FTogglePin, OnTogglePin)
    SLATE_END_ARGS()

    /** Creates the searchable property tree and binds its column callbacks. */
    void Construct(const FArguments& InArgs);

    /**
     * Follows the toolkit's effective selection, remembering the latest targets while locked.
     * @param Objects An empty list clears the tree and releases the lock.
     * @param bForceRefresh Releases the lock and rebuilds even for the same objects.
     */
    void SetObjects(const TArray<UObject*>& Objects, bool bForceRefresh = false);

    /** Shows children of the grid breadcrumb, including a single selected array element. */
    void SetRootPath(const TSharedRef<FPropertyPath>& InRootPath);

    /** Recomputes mixed values for the displayed objects without changing the lock or selection. */
    void RefreshValues();

private:
    using FNodePtr = TSharedPtr<IDetailTreeNode>;

    void ApplyTargets(bool bForceRefresh);
    FReply ToggleLock();
    const FSlateBrush* GetLockIcon() const;
    void HandleSearchChanged(const FText& Text);
    void HandleRowsRefreshed();
    void CollectNodes(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, TArray<FNodePtr>& OutNodes,
        const FPropertyPath* RootToFind = nullptr);
    void GetNodeChildren(FNodePtr Node, TArray<FNodePtr>& OutChildren) const;
    void HandleExpansionChanged(FNodePtr Node, bool bExpanded);
    TSharedRef<ITableRow> GenerateRow(FNodePtr Node, const TSharedRef<STableViewBase>& OwnerTable);

    /** Only branch keys survive regeneration, never the generator's old nodes. */
    TMap<FString, bool> ExpansionState = {};
    TMap<FNodePtr, TArray<FNodePtr>> ChildrenByNode = {};
    TArray<FNodePtr> RootNodes = {};
    TArray<TWeakObjectPtr<UObject>> LatestTargets = {};
    TSharedPtr<FPropertyPath> RootPath = nullptr;
    TSharedPtr<IPropertyRowGenerator> RowGenerator = nullptr;
    TSharedPtr<STreeView<FNodePtr>> TreeView = nullptr;
    FIsPinned IsPinned = {};
    FTogglePin OnTogglePin = {};
    uint8 bLocked : 1 = false;
    uint8 bFiltering : 1 = false;
};

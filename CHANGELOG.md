# Changelog

## 1.4.1

This release only fixes bugs. It supports Unreal Engine 5.6.

### Before you update

- **Update the whole team together**, before anyone saves a DTA with this version. Version 1.4.0 and older can crash with some files, or lose values when they save them:
  - They crash when they load a JSON file with instanced objects in an array, a set or a map inside another instanced object, or in a struct. They drop these objects from XML and YAML files.
  - They cannot read all values that the per-property asset bundle extender of this version writes. In XML and YAML files they lose every value that is stored with its bundles, in JSON files those in structs and in objects in a map.
  - They read the new form of XML map keys and texts wrongly: the key becomes `Item`, and the text has the characters `&#10;`. After a save, the right key is gone.
  - They cut the digits of decimal numbers in XML and YAML files again, leave out the quotes that some YAML texts need, and can leave out entries of maps with instanced objects.
- **If you cannot update yet:** use instanced objects only directly on the DTA or one at a time inside another instanced object, and not in structs. If the editor crashes after its start because of such a file, move the file out of the DTA folder (`Content/SGDynamicTextAssets/`), start the editor, and put the file back after the update.
- **After the update, in this order:**
  1. Search all DTA files for `_ClassName` and `/Engine/Transient`, and write down which files have them. A save removes these texts.
     - `_ClassName`: the file still has the data of its instanced objects. It loads now, and the next save writes the [documented form](Documentation/Serialization/JsonFormat.md#nested-instanced-objects). Properties of an instanced object with the names `DynamicTextAssetId`, `UserFacingId`, `Version` and `AssetBundleExtenderOverride` are not saved. To keep such a value, rename the property in the class and in the file before you save.
     - `/Engine/Transient`: an older version did not save the values of this object, and they cannot be restored. Set them again. If the object is in an `FInstancedStruct` or a `TOptional`, see [Known limitations](#known-limitations) first.
  2. Click **Validate All** in the DTA browser and read the Output Log, even when all DTAs passed. The pop-up message does not count Warnings. The log names each DTA that needs a repair with a Warning, or with an Error if the file cannot be loaded. Build machines can use `-run=SGDynamicTextAssetCook -validate`. Repair these files in a text editor:
     - **YAML, a text that ends with a colon:** put the text in double quotes. `TestString: Title:` becomes `TestString: "Title:"`. If the file has `TestString:` with the line `Title: null` below it, replace both lines by the same line.
     - **XML, a map key or a variable name with a space or another special character:** `<Fire Sword>5.0</Fire Sword>` becomes `<Item key="Fire Sword">5.0</Item>`. If the file cannot be loaded, the Error does not say which key is wrong. Look for element names that start or end with `/`, or that contain `<`, `>` or `"`, and repair them in the same way.
     - **XML, white space in a text:** write a line break as `&#10;`, a tab as `&#9;` and each further space as `&#32;`.
  3. Only then save, rename or duplicate DTAs. Open and save each XML and YAML DTA that uses the per-property asset bundle extender once, so that all its bundles get into the file. Do the same for JSON DTAs with this extender that have tagged properties inside structs or objects.
- **What a save with an older version already removed** does not come back with this update. Take it from source control, or enter it again. The entries under Fixed say what can be missing.
- **Manifests.** This version does not change a manifest that a later plugin version wrote. Version 1.4.0 and older overwrite it, so do not open a project with them after a later version upgraded its manifests. This protects only the manifests. When this version saves a DTA file of a later version, it can still remove values that only the later version knows.

### Fixed

**Crashes and lost data**

- Instanced objects in an array, a set or a map inside another instanced object, and in structs, now load in JSON, XML and YAML. Before, a JSON file with such a value crashed the editor and the cook at every load. JSON files still have all data. XML and YAML files lost these objects without a message, and after a save only source control has them. If the class of the objects has `DefaultToInstanced` and the property has no `Instanced`, for example a Blueprint variable, older versions did not save the objects in these places. The rule that leaves out the four property names in step 1 above is not new, but it now also holds in these places.
- Saving, loading, validating or cooking a DTA with soft references in map values no longer crashes. A cook can now add packages that it missed before, and validation no longer reports a missing asset that exists.
- A DTA file now keeps every entry of a map with instanced objects. Before, a save after someone deleted an entry could leave out the last entries of the map, in every file format and without a message. No tool can find these files. If your DTA classes have such maps, compare the files with older versions in source control.
- XML files now keep gameplay tags, tag containers and tag queries. Before, every load lost them. If nobody saved the DTA after a load, the tags are still in the file and come back at the next load, without a repair. For parent tags, see [Known limitations](#known-limitations).
- XML and YAML files now keep the members of Blueprint structs. Before, every load gave them their default value. If nobody saved the DTA after a load, the right values are still in the file and come back at the next load. In XML files, a member with a space in its name needs the repair in step 2 above first.
- XML files now keep whole map keys, the values of Blueprint variables with a space in their name, and the spaces, tabs and line breaks of texts. If your own tools read these files, they must know the attribute `key` and the character references. See [XML Format](Documentation/Serialization/XmlFormat.md#data-section).
- YAML files now keep texts that end with a colon. Before, such texts and list elements could get lost.
- YAML and XML files now keep all digits of decimal numbers.
  - Existing files have already lost digits: YAML files in numbers with more than six digits, XML files in numbers with more than six places after the point. For example, a rotation of 90 degrees in a transform became 90.000035 after a save and a load. Saving the files again does not bring the digits back. Enter the numbers again, or take them from an older file that still has them. A normal number field of the editor keeps only six places after the point, so write a number with more places into the file with a text editor.
  - Many decimal numbers get more digits at the next save, as in JSON files. For example, a float of 0.1 becomes 0.10000000149011612. The value is the same.
  - In XML files, very small numbers now have an exponent, such as 1e-07. If your own tools read these files, check that they understand it.

**Asset bundles**

- The [per-property asset bundle extender](Documentation/Serialization/AssetBundleExtenders.md#usgdtaperpropertyassetbundleextender) now works for XML and YAML. Values that are still wrapped in a file come back when the DTA is loaded. Values that an older version already saved as empty, and texts that it changed, come back only from source control. Step 3 above names the DTAs to save once.
- With this extender, a packaged game now also loads the assets of arrays, sets and maps when it loads their bundle. A bundle can load more assets than before, so it can take more time and memory.
- When a save with this extender cannot store the bundles of a path, one Warning now names every such property, also when the same path is stored with its bundles in another place.
- The class picker of the asset bundle extender mapping in the settings now offers only extenders. If your project copied the old form from the documentation, remove the `U` from the class name in your own `SGDTAClassType` tags. The Warning in the log names the wrong value.

**Async loads**

- Async loads by path no longer need a class.
- Bundles whose paths are all empty no longer leave the caller waiting.
- Every failed async load now calls back.

**Manifests, cooks and source control**

- **Behavior change:** A cook no longer writes manifests. After you add a DTA class, open the editor once and submit the changed type manifest before you cook. See [When Manifests Are Saved](Documentation/Advanced/TypeManifestSystem.md#when-manifests-are-saved).
- A changelist that holds the plugin's own files from the project folder `Content/_SGDynamicTextAssets/` passes the [pre-submit check](Documentation/Core/Validation.md#changelist-pre-submit) again. Version 1.4.0 added this check, and since then the file `SerializerExtenders/DTA_AssetBundles_Extenders.dta.json` in that folder made it fail. This concerns teams whose source control runs Unreal's changelist check, for example Perforce. DTAs in the same changelist are checked as before.

**Custom serializers and extenders**

- Custom serializers keep compiling. `SerializePropertyToValue` now writes the key `SG_INST_OBJ_CLASS` instead of `_ClassName` for instanced objects in containers and structs. If a custom serializer calls `DeserializeValueToProperty` for such a value, it now gets an Error instead of a crash. It can call the new function [`DeserializeValueToOwnedProperty`](Documentation/Advanced/CustomSerializerGuide.md#deserializevaluetoownedproperty), which also takes the owner.
- If your project has its own extender or serializer that writes YAML with fkYAML, it still cuts decimal numbers and loses texts that end with a colon. [Asset Bundle Extenders](Documentation/Serialization/AssetBundleExtenders.md#step-2-override-native_-methods) says how to avoid this, and what an extender for XML must keep.

**Documentation**

- [Settings](Documentation/Configuration/Settings.md) now names the right place of both settings pages, and both settings for the folder of the reference cache with their current defaults. It also lists the setting for the asset bundle icons.

### Known limitations

- Numbers in an `FInstancedStruct` or a `TOptional` property, and float or double values in the keys of a map, keep only six places after the point, in every file format, also in JSON. Two keys that are equal after rounding become one entry.
- In a packaged game, a member of a Blueprint struct can get its default value if its name has a space or another special character, or if it still has the name it got when it was added. This is true for every file format, also JSON. Give every member a name of your own that has only letters, digits and `_`. If DTA files already have a value for a member that you rename, change its name in these files too. Otherwise the next load does not find the value.
- The per-property asset bundle extender does not store the bundles of map keys and of a struct inside another struct. See [Arrays, Sets, and Maps](Documentation/Serialization/AssetBundleExtenders.md#arrays-sets-and-maps) for the full list and what to use instead.
- An instanced object inside an `FInstancedStruct` or a `TOptional` is still not saved, in every file format. The file has only a path to the object and not its values, so the values are lost after the next start of the editor and in a packaged game, and no message names the DTA. Put the object in a normal struct or directly on the DTA. The search for `/Engine/Transient` finds these files too.
- After a load from a DTA file, in every file format, a gameplay tag container does not know the parents of its tags. `HasTag()` with a parent tag gives `false`, for example with `Damage` when the container has `Damage.Fire`. `HasTagExact()` is right. Call `FillParentTags()` on the container in `PostDynamicTextAssetLoaded()`. This does not reach a DTA that is open in the editor, the validation and the cook, because the plugin does not call this function there.

## 1.4.0

### Added

- Added [engine data validation](Documentation/Core/Validation.md#when-validation-runs) for DTA saves, browser validation, cooks and changelist pre-submit, including `IsDataValid()` and enabled project validators. **Behavior change:** Project validators with catch-all `CanValidateAsset` rules now see transient DTAs. Engine errors now block DTA saves and fail cook validation. Addresses [issue #6](https://github.com/Start-Games-Open-Source/SGDynamicTextAssets/issues/6).

## 1.3.0

### Added

- Added the DTA Property Matrix for bulk editing selections across asset classes and JSON, XML or YAML formats. The matrix shares editor instances, dirty state, save and revert behavior with single-asset editors. See [Property Matrix](Documentation/Editor/DynamicTextAssetBrowser.md#property-matrix). Addresses [issue #25](https://github.com/Start-Games-Open-Source/SGDynamicTextAssets/issues/25).
- Added **Edit in Property Matrix** to the DTA browser context menu and toolbar, and the `SGDTA.PropertyMatrix <path>` developer console command.
- Added **Save All**, **Save Selected**, **Revert Selected** and **Revert All** to the matrix. Save All reports validation errors and warnings in one dialog grouped by file, runs one source-control preflight and batch checkout, and resolves files that are read-only on disk in one Make Writable, Skip or Cancel dialog. Saving is partial-success, and the result notification reports **Saved X of Y** with per-file details.
- Added a close prompt for matrices with unsaved DTAs that offers Save All, Revert or Cancel.
- Added **Open Selected** to the matrix toolbar. It opens each selected row in its own DTA editor, or focuses the editor already open for it, and the editor shows the matrix's unsaved edits. Opening more than 10 DTAs asks for confirmation, as the browser's Open action does.
- Added multi-object support to the plugin's property customizations (DTA reference, asset type ID, class ID, serializer format and DTA ID), so the matrix Details view edits every selected DTA. Identity fields stay read-only and show **Multiple values** when they differ.
- Added Property Matrix automation tests under `Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix`.

### Changed

- A DTA open in a single editor and in a Property Matrix now shares one in-memory object. Edits, dirty state, saves, reverts, renames, deletes, format conversions, and undo and redo stay consistent across both windows.
- The editor shutdown dialog lists each unsaved DTA once, even when it is dirty in both a single editor and a matrix.
- The single DTA editor hides the engine's Property Matrix button in its Details panel. Open a matrix from the DTA browser instead.
- `SGDynamicTextAssetsEditor` now lists `UnrealEd` as a public dependency because its public toolkit headers include `UnrealEd` types. Modules that depend on `SGDynamicTextAssetsEditor` receive it transitively.

### Known limitations

- The browser toolbar enables **Edit in Property Matrix** for one or more selected DTAs. The intended rule requires two or more.
- Save writability checks use only the file's on-disk read-only attribute.

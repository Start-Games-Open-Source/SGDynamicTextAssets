# XML Format

[Back to Table of Contents](../TableOfContents.md)

## File Extension and Location

XML dynamic text asset files use the `.dta.xml` extension and are stored under `Content/SGDynamicTextAssets/` in directories based on the class hierarchy:

```
Content/SGDynamicTextAssets/WeaponData/excalibur.dta.xml
Content/SGDynamicTextAssets/WeaponData/SwordData/enchanted_blade.dta.xml
Content/SGDynamicTextAssets/QuestData/main_quest_001.dta.xml
```

## XML Schema

Every `.dta.xml` file follows this structure:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<DynamicTextAsset>
    <sgFileInformation>
        <type>UWeaponData</type>
        <version>1.0.0</version>
        <id>A1B2C3D4-E5F6-7890-ABCD-EF1234567890</id>
        <userfacingid>excalibur</userfacingid>
        <fileFormatVersion>1.0.0</fileFormatVersion>
    </sgFileInformation>
    <data>
        <DisplayName>Excalibur</DisplayName>
        <BaseDamage>50.0</BaseDamage>
        <AttackSpeed>1.2</AttackSpeed>
        <MeshAsset>/Game/Meshes/Weapons/Excalibur.Excalibur</MeshAsset>
    </data>
</DynamicTextAsset>
```

### Root Element

The root element is always `<DynamicTextAsset>`. It contains exactly two child elements: `<sgFileInformation>` and `<data>`.

### Metadata Block

The `<sgFileInformation>` element contains four child elements with the same keys used across all serializer formats:

| Element | Description |
|---------|-------------|
| `<type>` | The `FSGDynamicTextAssetTypeId` GUID when available (preferred), or the UClass name including prefix as a fallback (e.g., `UWeaponData`) |
| `<version>` | Semantic version in `Major.Minor.Patch` format |
| `<id>` | The unique identifier in standard GUID format |
| `<userfacingid>` | Human-readable identifier for display and lookups |
| `<fileFormatVersion>` | Serializer format structural version in `Major.Minor.Patch` format. Defaults to `1.0.0` if absent. Written automatically on save. |

### Data Section

The `<data>` element contains child elements for each serialized UPROPERTY field. Property values are represented as follows:

**Scalar values** are stored as text content:
```xml
<BaseDamage>50.0</BaseDamage>
<WeaponName>Excalibur</WeaponName>
<IsLegendary>true</IsLegendary>
```

**Numbers** keep all their digits, so a value is exactly the same after a save and a load. For example, a `float` of 1.2 is `1.2000000476837158` in the file, because this is its real value. A very small number has an exponent, such as `1e-07`. A number that you type by hand can be shorter.

> **Limit in every file format (JSON, XML and YAML):** Numbers in an `FInstancedStruct` or a `TOptional` property, and `float` or `double` values in the keys of a map, keep only six places after the point. Two keys that are equal after rounding to six places become one entry.

**Arrays** use repeated `<Item>` child elements:
```xml
<Tags>
    <Item>fast</Item>
    <Item>heavy</Item>
</Tags>
```

**Nested structs** are represented as child elements matching field names:
```xml
<ArmorStats>
    <BaseArmor>50</BaseArmor>
    <MaxDurability>100</MaxDurability>
</ArmorStats>
```

> **Blueprint structs:** Give each member of a struct that you made in the editor a name of your own that has only letters, digits and `_`. A packaged game may not find a member with a space or another special character in its name, or a member that still has the name it got when it was added. The member then has its default value there. If you rename a member later, change its name in the DTA files too. This is true for JSON, XML and YAML.

**Maps** have one child element for each entry. The name of the element is the key:
```xml
<DamageModifiers>
    <Fire>1.5</Fire>
    <Ice>0.8</Ice>
    <Item key="Fire Sword">2.0</Item>
</DamageModifiers>
```

The XML parser of the engine cannot give back every key as the name of an element. The plugin writes such a key in the attribute `key` of an `<Item>` element. These keys need this form:

- A key with a space, a tab or a line break, for example `Fire Sword`
- A key that starts or ends with `/`, for example the path of an asset
- A key with `<` or `>`, and most keys with `"`
- An empty key: `<Item key="">`

If you are not sure, use `<Item key="...">`. The plugin reads it for every key. In the attribute, write `&` as `&#38;`, `<` as `&#60;`, `>` as `&#62;` and `"` as `&#34;`.

The names of Blueprint variables and of members of Blueprint structs follow the same rule, for example `<Item key="Max Damage">3.0</Item>`.

When the editor loads a file with a name or a text that the parser cuts, for example `<Fire Sword>`, it logs a Warning with the name of the DTA and the elements. Repair the file before you save the DTA. After a save, the file has only the cut form.

### XML Escaping

Special characters in string values are automatically escaped during serialization and unescaped during deserialization:

| Character | Escaped Form |
|-----------|-------------|
| `&` | `&amp;` |
| `<` | `&lt;` |
| `>` | `&gt;` |
| `"` | `&quot;` |
| `'` | `&apos;` |
| Tab | `&#9;` |
| Line break (LF) | `&#10;` |
| Carriage return (CR) | `&#13;` |
| Space at the start or the end of a text, or after other white space | `&#32;` |

The XML parser of the engine makes one space of all white space between two words. So if you edit a file by hand, write a line break in a text as `&#10;`, a tab as `&#9;` and each further space as `&#32;`:

```xml
<Description>First line&#10;Second line with two &#32;spaces</Description>
```

The plugin also reads other character references, decimal (`&#10;`) and hexadecimal (`&#xA;`).

## FSGDynamicTextAssetXmlSerializer

The XML serializer implementation. Inherits from `FSGDynamicTextAssetSerializerBase` and implements the full `ISGDynamicTextAssetSerializer` interface.

- **TypeId:** `2`
- **Extension:** `.dta.xml`
- **Format Name:** XML

### Implementation Details

- **Reading:** Uses Unreal's built-in `XmlParser` module (`FXmlFile`) for DOM-based parsing
- **Writing:** Constructs XML strings manually (the `XmlParser` module is read-only)
- **Property conversion:** Uses the `FSGDynamicTextAssetSerializerBase` JSON-intermediate helpers (`SerializePropertyToValue` / `DeserializeValueToProperty` / `DeserializeValueToOwnedProperty`), keeping format-specific complexity contained to the XML-to-FJsonValue bridge

### Dependencies

The XML serializer requires the `XmlParser` module, which is added to `PublicDependencyModuleNames` in `SGDynamicTextAssetsRuntime.Build.cs`.

### Interface Methods

All methods are inherited from `ISGDynamicTextAssetSerializer`. See [SerializerInterface.md](SerializerInterface.md) for the full interface contract.

| Method | Description |
|--------|-------------|
| `SerializeProvider` | Converts a provider's properties to formatted XML with 4-space indentation (UTF-8) |
| `DeserializeProvider` | Parses XML via `FXmlFile`, reconstructs `FJsonObject` tree from XML elements, then populates UPROPERTY fields via reflection |
| `ValidateStructure` | Validates that an XML string parses correctly and has the required structure (`<DynamicTextAsset>` root with `<sgFileInformation>` and `<data>` children) |
| `ExtractFileInfo` | Extracts all four file information fields from the `<sgFileInformation>` element without full deserialization |
| `UpdateFieldsInPlace` | Updates metadata fields within an already-serialized XML string in-place |
| `GetDefaultFileContent` | Generates the initial XML file content for a new dynamic text asset |
| `GetSerializerTypeId` | Returns `2` |

### Registration

The XML serializer is registered automatically in `SGDynamicTextAssetsRuntimeModule::StartupModule()` via:

```cpp
FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDynamicTextAssetXmlSerializer>();
```

See [SerializerInterface.md](SerializerInterface.md) for the full registration pattern.

## Asset Bundle Metadata

When a dynamic text asset has soft reference properties tagged with `meta=(AssetBundles="...")`, the serializer writes an `<sgdtAssetBundles>` element at the root level alongside `<sgFileInformation>` and `<data>`. This element is a snapshot of the bundle data extracted from the object's UPROPERTY meta tags.

### Format

Each bundle is represented as a `<bundle>` element with a `name` attribute. Entries within a bundle are `<entry>` elements with `property` and `path` attributes.

```xml
<?xml version="1.0" encoding="UTF-8"?>
<DynamicTextAsset>
    <sgFileInformation> ... </sgFileInformation>
    <data> ... </data>
    <sgdtAssetBundles>
        <bundle name="Visual">
            <entry property="UWeaponData.MeshAsset" path="/Game/Weapons/Meshes/Sword.Sword"/>
            <entry property="UWeaponData.ImpactMaterial" path="/Game/Weapons/Materials/ImpactMat.ImpactMat"/>
        </bundle>
        <bundle name="Audio">
            <entry property="UWeaponData.ImpactMaterial" path="/Game/Weapons/Materials/ImpactMat.ImpactMat"/>
            <entry property="UWeaponData.FireSound" path="/Game/Audio/Weapons/FireSFX.FireSFX"/>
        </bundle>
    </sgdtAssetBundles>
</DynamicTextAsset>
```

### Behavior

- The `<sgdtAssetBundles>` element is only written if the object has at least one bundled soft reference with a valid (non-null) path.
- Properties tagged with multiple bundles (e.g., `meta=(AssetBundles="Visual,Audio")`) appear in each named bundle.
- Properties without the `AssetBundles` meta tag are not included.
- Container properties (`TArray`, `TMap`, `TSet`) tagged with `AssetBundles` propagate their bundle names to inner soft reference elements.
- During deserialization in **editor builds**, the `<sgdtAssetBundles>` element is informational only - bundle data is re-extracted from UPROPERTY meta tags after properties are populated. In **packaged builds**, this element is the primary source since property metadata is stripped.

### Extraction Without Full Deserialization

The `ExtractSGDTAssetBundles()` method on the serializer can parse the `<sgdtAssetBundles>` element from an XML string without deserializing the full object. This is useful for cook pipelines and editor tooling.

## Instanced Object Serialization

Properties declared with `UPROPERTY(Instanced)` are serialized inline within the `<data>` block. Each instanced sub-object is represented as an XML element containing a `<SG_INST_OBJ_CLASS>` child element that stores the full class path, followed by child elements for the sub-object's own UPROPERTY fields.

### Reserved Key

| Element | Value | Description |
|---------|-------|-------------|
| `<SG_INST_OBJ_CLASS>` | Full class path string | Identifies the runtime UClass for deserialization |

The class path is produced by `UClass::GetPathName()`:
- **C++ classes:** `/Script/ModuleName.ClassName` (e.g., `/Script/MyGame.UFireDamageConfig`)
- **Blueprint classes:** `/Game/Path/BP_Name.BP_Name_C` (e.g., `/Game/Configs/BP_IceDamage.BP_IceDamage_C`)

`SG_INST_OBJ_CLASS` is always a **child element**, not an XML attribute. The XML serializer uses the JSON-intermediate architecture (`SerializeInstancedObjectToValue` / `DeserializeValueToInstancedObject` on `FSGDynamicTextAssetSerializerBase`), with `JsonValueToXmlElement` and `XmlNodeToJsonValue` bridging between formats.

### Single Instanced Object

A non-null instanced object is an element containing `<SG_INST_OBJ_CLASS>` plus its properties:

```xml
<data>
    <DamageConfig>
        <SG_INST_OBJ_CLASS>/Script/MyGame.UFireDamageConfig</SG_INST_OBJ_CLASS>
        <BaseDamage>50.0</BaseDamage>
        <BurnDuration>3.0</BurnDuration>
    </DamageConfig>
</data>
```

A null (unset) instanced object is a self-closing tag:

```xml
<data>
    <DamageConfig/>
</data>
```

### Polymorphic Instanced Objects

Since `<SG_INST_OBJ_CLASS>` stores the actual runtime type, a property typed as a base class can hold any subclass:

```xml
<data>
    <DamageConfig>
        <SG_INST_OBJ_CLASS>/Script/MyGame.UPoisonDamageConfig</SG_INST_OBJ_CLASS>
        <BaseDamage>25.0</BaseDamage>
        <PoisonStacks>5</PoisonStacks>
        <TickInterval>1.5</TickInterval>
    </DamageConfig>
</data>
```

### Array of Instanced Objects

Arrays use repeated `<Item>` child elements. Supports mixed types and null entries (self-closing `<Item/>`):

```xml
<data>
    <StatusEffects>
        <Item>
            <SG_INST_OBJ_CLASS>/Script/MyGame.UBurnEffect</SG_INST_OBJ_CLASS>
            <Duration>5.0</Duration>
            <DamagePerTick>10.0</DamagePerTick>
        </Item>
        <Item>
            <SG_INST_OBJ_CLASS>/Game/Effects/BP_FreezeEffect.BP_FreezeEffect_C</SG_INST_OBJ_CLASS>
            <Duration>3.0</Duration>
            <SlowPercent>0.5</SlowPercent>
        </Item>
        <Item/>
    </StatusEffects>
</data>
```

### Map with Instanced Object Values

Each map entry is an element with the key as its name, and the element contains the instanced object. A key that cannot be the name of an element is in the attribute `key` of an `<Item>` element, as in other maps:

```xml
<data>
    <ElementalConfigs>
        <Fire>
            <SG_INST_OBJ_CLASS>/Script/MyGame.UFireConfig</SG_INST_OBJ_CLASS>
            <Intensity>1.0</Intensity>
        </Fire>
        <Item key="Black Ice">
            <SG_INST_OBJ_CLASS>/Script/MyGame.UIceConfig</SG_INST_OBJ_CLASS>
            <FreezeChance>0.3</FreezeChance>
        </Item>
    </ElementalConfigs>
</data>
```

### Nested Instanced Objects

Instanced objects can contain their own instanced sub-objects. Nesting is handled recursively:

```xml
<data>
    <WeaponBehavior>
        <SG_INST_OBJ_CLASS>/Script/MyGame.UMeleeWeaponBehavior</SG_INST_OBJ_CLASS>
        <ComboCount>3</ComboCount>
        <HitEffect>
            <SG_INST_OBJ_CLASS>/Script/MyGame.USlashEffect</SG_INST_OBJ_CLASS>
            <ParticleScale>1.5</ParticleScale>
        </HitEffect>
    </WeaponBehavior>
</data>
```

The same form is used in an array, a set or a map of instanced objects inside another instanced object. It is also used for an instanced object in a struct, on the DTA or inside an object. The struct can also be in an array, a set or a map.

In this example, `HitEffects` is an array, `PassiveEffects` is a set, `ElementalEffects` is a map, and `FinisherSlot` is a struct. `SG_STRUCT_TYPE` is the name of the struct type. Each map entry is an element with the key as its name, or an `<Item key="...">` element:

```xml
<data>
    <WeaponBehavior>
        <SG_INST_OBJ_CLASS>/Script/MyGame.UComboWeaponBehavior</SG_INST_OBJ_CLASS>
        <HitEffects>
            <Item>
                <SG_INST_OBJ_CLASS>/Script/MyGame.USlashEffect</SG_INST_OBJ_CLASS>
                <ParticleScale>1.5</ParticleScale>
            </Item>
            <Item>None</Item>
        </HitEffects>
        <PassiveEffects>
            <Item>
                <SG_INST_OBJ_CLASS>/Script/MyGame.UGlowEffect</SG_INST_OBJ_CLASS>
                <Brightness>2.0</Brightness>
            </Item>
        </PassiveEffects>
        <ElementalEffects>
            <Fire>
                <SG_INST_OBJ_CLASS>/Script/MyGame.UBurnEffect</SG_INST_OBJ_CLASS>
                <Duration>5.0</Duration>
            </Fire>
        </ElementalEffects>
        <FinisherSlot>
            <effect>
                <SG_INST_OBJ_CLASS>/Script/MyGame.USlashEffect</SG_INST_OBJ_CLASS>
                <ParticleScale>3.0</ParticleScale>
            </effect>
            <SG_STRUCT_TYPE>WeaponEffectSlot</SG_STRUCT_TYPE>
        </FinisherSlot>
    </WeaponBehavior>
</data>
```

An empty entry in these places is the text `None`, not an empty element.

An instanced object in an `FInstancedStruct` or a `TOptional` is not saved. The file has only its path.

> **Version 1.4.0 or older:** Each load loses the instanced objects in these places without a message, and the next save removes them from the file. Use instanced objects only directly on the DTA (also in an array, a set or a map), or one at a time inside another instanced object. Do not use them in structs.
>
> Search your files for `_ClassName` and `/Engine/Transient`. A file with `_ClassName` loads after you update the plugin, and the next save writes the new form. A value with `/Engine/Transient` was never saved, so you must set it again.

[Back to Table of Contents](../TableOfContents.md)

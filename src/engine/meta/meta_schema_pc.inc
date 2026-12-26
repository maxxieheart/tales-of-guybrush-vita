// The PC 2011 build's class layouts that differ from the iPad's (meta_schema.inc), extracted
// from MonkeyIsland101.exe by tools/ghidra/pc_layouts.py and written by gen_pc_schema.py
// (RECON.md). Used when the mounted archives are the PC's (version 8). Generated: do not edit.

// ActingPalette: 12 members,  bytes
static const MetaMemberDef kPc_ActingPalette[] = {
    {"Baseclass_ActingOverridablePropOwner", "ActingOverridablePropOwner", 0x10},
    {"Baseclass_UID::Owner", "UID::Owner", 0x10},
    {"mName", "String", 0x0},
    {"mActiveDuring", "ActingPalette::EnumActiveDuring", 0x0},
    {"mTimeBetweenActions", "TRange<float>", 0x0},
    {"mFirstActionDelayRange", "TRange<float>", 0x0},
    {"mSpilloutBufPreRange", "TRange<float>", 0x0},
    {"mSpilloutBufPostRange", "TRange<float>", 0x0},
    {"mResourcePtrs", "DCArray<Ptr<ActingResource>>", 0x1},
    {"mGroupMembershipUID", "int", 0x0},
    {"mFlags", "Flags", 0x0},
    {"mFirstActionEndRel", "ActingPalette::EnumEndRelativeTo", 0x0},
};
// ActingPaletteClass: 9 members, 120 bytes
static const MetaMemberDef kPc_ActingPaletteClass[] = {
    {"Baseclass_UID::Generator", "UID::Generator", 0x10},
    {"Baseclass_UID::Owner", "UID::Owner", 0x10},
    {"Baseclass_ActingOverridablePropOwner", "ActingOverridablePropOwner", 0x10},
    {"mName", "String", 0x0},
    {"mPalettePtrs", "DCArray<Ptr<ActingPalette>>", 0x1},
    {"mPaletteGroupPtrs", "DCArray<Ptr<ActingPaletteGroup>>", 0x1},
    {"mAlternateNames", "DCArray<String>", 0x0},
    {"mDefaultPaletteGroupID", "int", 0x0},
    {"mFlags", "Flags", 0x0},
};
// ActingPaletteGroup: 8 members,  bytes
static const MetaMemberDef kPc_ActingPaletteGroup[] = {
    {"Baseclass_UID::Owner", "UID::Owner", 0x10},
    {"mName", "String", 0x0},
    {"mIdle", "AnimOrChore", 0x0},
    {"mTalkingIdle", "AnimOrChore", 0x0},
    {"mWeight", "float", 0x0},
    {"mTransitionIn", "AnimOrChore", 0x0},
    {"mTransitionOut", "AnimOrChore", 0x0},
    {"mIdleTransitionTimeOverride", "float", 0x0},
};
// D3DMesh::SkinningEntry: 3 members, 16 bytes
static const MetaMemberDef kPc_D3DMesh__SkinningEntry[] = {
    {"mNumVerts", "unsigned_int", 0x0},
    {"mBoneCount", "unsigned_int", 0x0},
    {"mBoneIndex", "SArray<unsigned_short,3>", 0x0},
};
// D3DMesh::TriangleSet: 67 members, 544 bytes
static const MetaMemberDef kPc_D3DMesh__TriangleSet[] = {
    {"mVertexShaderName", "Symbol", 0x0},
    {"mPixelShaderName", "Symbol", 0x0},
    {"mBonePaletteIndex", "int", 0x0},
    {"mBoneMatrixIndex", "int", 0x0},
    {"mGeometryFormat", "int", 0x0},
    {"mMinVertIndex", "int", 0x0},
    {"mMaxVertIndex", "int", 0x0},
    {"mStartIndex", "int", 0x0},
    {"mNumPrimitives", "int", 0x0},
    {"mLightingGroup", "Symbol", 0x0},
    {"mBoundingBox", "BoundingBox", 0x0},
    {"mBoundingSphere", "Sphere", 0x0},
    {"mDiffuseTextureIndex", "int", 0x0},
    {"mLightMapTextureIndex", "int", 0x0},
    {"mhDiffuseMap", "Handle<T3Texture>", 0x0},
    {"mhSpecularColorMap", "Handle<T3Texture>", 0x0},
    {"mhDetailMap", "Handle<T3Texture>", 0x0},
    {"mhLightMap", "Handle<T3Texture>", 0x0},
    {"mhBumpMap", "Handle<T3Texture>", 0x0},
    {"mhAmbientMap", "Handle<T3Texture>", 0x0},
    {"mhOutlineDiscontinuityMap", "Handle<T3Texture>", 0x0},
    {"mhToonLightQuantized", "Handle<T3Texture>", 0x0},
    {"mbHasPixelShader_RemoveMe", "bool", 0x0},
    {"mTriStrips", "DCArray<unsigned_short>", 0x0},
    {"mNumTotalIndices", "int", 0x0},
    {"mbDoubleSided", "bool", 0x0},
    {"mbBumpEffectsSpecular", "bool", 0x0},
    {"mfBumpHeight", "float", 0x0},
    {"mbBumpAsNormalMap", "bool", 0x0},
    {"mhEnvMap", "Handle<T3Texture>", 0x0},
    {"mfEccentricity", "float", 0x0},
    {"mSpecularColor", "Color", 0x0},
    {"mAmbientColor", "Color", 0x0},
    {"mbSelfIlluminated", "bool", 0x0},
    {"mToonMaterialColor", "Color", 0x0},
    {"mToonOutlineColor", "Color", 0x0},
    {"mToonOutlineSize", "float", 0x0},
    {"mToonOffset", "Vector2", 0x0},
    {"mToonEnvLighting", "bool", 0x0},
    {"mToonNoNormalDeform", "bool", 0x0},
    {"mNeedSWSkinning", "bool", 0x0},
    {"mNeedComputeOutline", "bool", 0x0},
    {"mNeedRenderOutline", "bool", 0x0},
    {"mToonMaxZConstOutlineSize", "float", 0x0},
    {"mToonMinZConstOutlineSize", "float", 0x0},
    {"mGlowIntensity", "float", 0x0},
    {"mReceiveShadowIntensity", "float", 0x0},
    {"mReceiveShadows", "bool", 0x0},
    {"mCastShadows", "bool", 0x0},
    {"mAlphaMode", "int", 0x40},
    {"mfReflectivity", "float", 0x0},
    {"mToonNumShades", "int", 0x40},
    {"mbToonRendering", "bool", 0x0},
    {"mbVertexAnimation", "bool", 0x0},
    {"mUVGenMode", "int", 0x40},
    {"mUVScreenSpaceScaling", "float", 0x0},
    {"mUVScreenSpaceZoom", "bool", 0x0},
    {"mbHasOctree", "bool", 0x0},
    {"mSpecularOnAlpha", "float", 0x0},
    {"mToonSphericalNormals", "bool", 0x0},
    {"mToonSphericalNormalBoneName", "String", 0x0},
    {"mbVertexAlpha", "bool", 0x0},
    {"mbCameraFacing", "bool", 0x0},
    {"mCameraFacingType", "int", 0x0},
    {"mLocalTransform", "Transform", 0x0},
    {"mSubsurfaceScateringRadius", "float", 0x0},
    {"mhSubsurfaceScateringMap", "Handle<T3Texture>", 0x0},
};
// T3Texture: 27 members, 256 bytes
static const MetaMemberDef kPc_T3Texture[] = {
    {"mSamplerState", "T3SamplerStateBlock", 0x0},
    {"mName", "String", 0x0},
    {"mImportName", "String", 0x0},
    {"mToolProps", "ToolProps", 0x20},
    {"mbHasTextureData", "bool", 0x0},
    {"mbIsMipMapped", "bool", 0x0},
    {"mbEmbedMipMaps", "bool", 0x0},
    {"mNumMipLevels", "unsigned_int", 0x0},
    {"mD3DFormat", "int", 0x40},
    {"mWidth", "unsigned_int", 0x0},
    {"mHeight", "unsigned_int", 0x0},
    {"mWiiForceWidth", "unsigned_int", 0x0},
    {"mWiiForceHeight", "unsigned_int", 0x0},
    {"mbWiiForceUncompressed", "bool", 0x0},
    {"mType", "int", 0x0},
    {"mTextureDataFormats", "Flags", 0x0},
    {"mTplTexutreDataSize", "int", 0x0},
    {"mTplAlphaDataSize", "int", 0x0},
    {"mJPEGTextureDataSize", "int", 0x0},
    {"mAlphaMode", "int", 0x40},
    {"mWiiTextureFormat", "int", 0x40},
    {"mbAlphaHDR", "bool", 0x0},
    {"mbEncrypted", "bool", 0x0},
    {"mDetailMapBrightness", "float", 0x0},
    {"mNormalMapFmt", "unsigned_long", 0x0},
    {"mbEnablePreview", "bool", 0x1},
    {"mbForcePreviewRebuild", "bool", 0x1},
};
// D3DMesh: 30 members,  bytes
static const MetaMemberDef kPc_D3DMesh[] = {
    {"mName", "String", 0x0},
    {"mVersion", "int", 0x0},
    {"mbDeformable", "bool", 0x0},
    {"mBoundingBox", "BoundingBox", 0x0},
    {"mBoundingSphere", "Sphere", 0x0},
    {"mTriangleSets", "DCArray<D3DMesh::TriangleSet>", 0x0},
    {"mVertexAnimations", "DCArray<D3DMesh::VertexAnimation>", 0x0},
    {"mBonePalettes", "DCArray<DCArray<D3DMesh::PaletteEntry>>", 0x0},
    {"mSkinningData", "DCArray<D3DMesh::SkinningEntry>", 0x0},
    {"mBoneData", "DCArray<D3DMesh::BoneEntry>", 0x0},
    {"mbLightmaps", "bool", 0x0},
    {"mbLowQualityRender", "bool", 0x0},
    {"mbVertexAlphaSupport", "bool", 0x0},
    {"mbMeshHasVertexAlpha", "bool", 0x0},
    {"mTriangleStripState", "int", 0x0},
    {"mbMeshHasSmoothNormalsSupport", "bool", 0x0},
    {"mAnimatedVertexCount", "int", 0x0},
    {"mFlags", "Flags", 0x0},
    {"mDiffuseTextureNames", "DCArray<String>", 0x0},
    {"mDetailTextureNames", "DCArray<String>", 0x0},
    {"mLightmapTextureNames", "DCArray<String>", 0x0},
    {"mBumpmapTextureNames", "DCArray<String>", 0x0},
    {"mEnvironmentTextureNames", "DCArray<String>", 0x0},
    {"mbToonRendering", "bool", 0x0},
    {"mbToonLighting", "bool", 0x0},
    {"mToonOutlineSize", "float", 0x0},
    {"mToonMaxZConstOutlineSize", "float", 0x0},
    {"mToonMinZConstOutlineSize", "float", 0x0},
    {"mToolAnimatedVertexEntries", "DCArray<D3DMesh::AnimatedVertexEntry>", 0x0},
    {"mToolAnimatedVertexGroupEntries", "Map<Symbol,D3DMesh::AnimatedVertexGroupEntry,std::less<Symbol>>", 0x0},
};
// T3IndexBuffer: 4 members,  bytes
static const MetaMemberDef kPc_T3IndexBuffer[] = {
    {"mbLocked", "bool", 0x0},
    {"mFormat", "int", 0x0},
    {"mNumIndicies", "int", 0x0},
    {"mFlags", "Flags", 0x0},
};
// T3VertexBuffer: 4 members,  bytes
static const MetaMemberDef kPc_T3VertexBuffer[] = {
    {"mNumVerts", "int", 0x0},
    {"mVertSize", "int", 0x0},
    {"mType", "int", 0x0},
    {"mFlags", "Flags", 0x0},
};

#define TOMI_PC_TYPES \
    {"ActingPalette", 0x0, 1, 0, 12, 0, kPc_ActingPalette}, \
    {"ActingPaletteClass", 0x0, 1, 0, 9, 120, kPc_ActingPaletteClass}, \
    {"ActingPaletteGroup", 0x0, 0, 0, 8, 0, kPc_ActingPaletteGroup}, \
    {"D3DMesh::SkinningEntry", 0x0, 0, 0, 3, 16, kPc_D3DMesh__SkinningEntry}, \
    {"D3DMesh::TriangleSet", 0x0, 1, 0, 67, 544, kPc_D3DMesh__TriangleSet}, \
    {"T3Texture", 0x200000, 1, 0, 27, 256, kPc_T3Texture}, \
    {"D3DMesh", 0x200000, 1, 0, 30, 0, kPc_D3DMesh}, \
    {"T3IndexBuffer", 0x0, 1, 0, 4, 0, kPc_T3IndexBuffer}, \
    {"T3VertexBuffer", 0x0, 1, 0, 4, 0, kPc_T3VertexBuffer}, \


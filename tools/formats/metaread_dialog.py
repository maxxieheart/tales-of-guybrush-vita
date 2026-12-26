"""Dialog and language data for metaread.py: .dlg (DialogResource), .dlog (Dlg), .landb
(LanguageDB), .langdb (LanguageDatabase). iPad functions in brackets; docs/formats.md 2.

Note the extensions: in this build **.dlg files are DialogResource** (the old dialog system the
game's 26 dialogs use) and **.dlog files are Dlg** (the newer node-based system; only the two
menu files cms.dlog / bttf.dlog), read from the class table of every file.

Most of these classes have their own Serialize that is "generic + bookkeeping"; the ones below
read extra data after (or instead of) their members.
"""

# Types the schema dump has no member list for (their description is built inline in
# MetaClassDescription_Typed<T>::GetMetaClassDescription, which DumpMetaDescs.java did not run):
#   UID::Generator 0x10fcf8: one member at +4 (int); DlgObjID 0x16f90c: one member at +0
#   (a Symbol, from the data); LocalizeInfo 0x16fb54: one member at +0 (Flags).
EXTRA_MEMBERS = {
    'UID::Generator': [('miNextUniqueID', 'int', 0)],
    'DlgObjID': [('mID', 'Symbol', 0)],
    'LocalizeInfo': [('mFlags', 'Flags', 0)],
}

DIALOG_ELEMS = ['DialogDialog', 'DialogBranch', 'DialogItem', 'DialogExchange', 'DialogLine', 'DialogText']


def flags_of(v, name='mFlags'):
    f = v.get(name, 0)
    return f.get('mFlags', 0) if isinstance(f, dict) else f


def read_dialog_resource(r, t):
    # DialogResource::MetaOperation_Serialize 0x2a9ef0: the members, then six ints (number of
    # dialogs, branches, items, exchanges, lines, texts), then per kind
    # (ReadDialogElems<T> 0x2ae378): count x int id, then count x T (no block around each).
    v = r.generic('DialogResource')
    counts = [r.take('<i') for _ in DIALOG_ELEMS]
    for kind, n in zip(DIALOG_ELEMS, counts):
        if n < 0 or n > 100000: raise r.error('bad %s count %d' % (kind, n))
        ids = [r.take('<i') for _ in range(n)]
        v[kind] = dict(zip(ids, [r.read(kind) for _ in range(n)]))
    return v


def read_dialog_base(r, t):
    # DialogBase::MetaOperation_Serialize 0x27ec28: the members; then a Rule when mFlags bit 0
    # is set; then DCArray<StyleGuideRef> when mbHasStyleGuides.
    v = r.generic('DialogBase')
    if flags_of(v) & 1: v['rule'] = r.read('Rule')
    if v.get('mbHasStyleGuides'): v['styleGuides'] = r.read('DCArray<StyleGuideRef>')
    return v


def read_count_then(r, what, fn):
    n = r.take('<i')
    if n < 0 or n > 100000: raise r.error('bad %s count %d' % (what, n))
    return [fn() for _ in range(n)]


def read_note_collection(r, t):
    # NoteCollection::MetaOperation_Serialize 0x41aeb8: members, int n, n x Note
    v = r.generic('NoteCollection')
    v['notes'] = read_count_then(r, 'note', lambda: r.read('Note'))
    return v


def read_note(r, t):
    # Note::MetaOperation_Serialize 0x418110: members, int n, n x Note::Entry
    v = r.generic('Note')
    v['entries'] = read_count_then(r, 'note entry', lambda: r.read('Note::Entry'))
    return v


def read_heap_obj(r):
    # ReadHeapObjPtrToBase<T> 0x2b7680: Symbol of the concrete class name, then the object
    cls = r.symbol()
    if cls.startswith('#'): raise r.error('unknown class %s' % cls)
    o = r.read(cls)
    o['__class'] = cls
    return o


def read_dlg(r, t):
    # Dlg::MetaOperation_Serialize 0x2b54b4: members, int n, n x DlgFolder, int m, m x
    # (class Symbol + DlgNode subclass)
    v = r.generic('Dlg')
    v['folders'] = read_count_then(r, 'folder', lambda: r.read('DlgFolder'))
    v['nodes'] = read_count_then(r, 'node', lambda: read_heap_obj(r))
    return v


def read_dlg_child_set(r, t):
    # DlgChildSet::MetaOperation_Serialize 0x2bee98 (no generic part): int n, n x heap DlgChild
    return {'children': read_count_then(r, 'child', lambda: read_heap_obj(r))}


def read_dlg_condition_set(r, t):
    # DlgConditionSet::MetaOperation_Serialize 0x2bfcac: int n, n x heap DlgCondition
    return {'conditions': read_count_then(r, 'condition', lambda: read_heap_obj(r))}


def read_dlg_object_props(r, t):
    # DlgObjectProps::MetaOperation_Serialize 0x2d2bdc: members, then a PropertySet for each of
    # the flags 1, 2, 4 that is set (Serialize(PropsTypeT) 0x2d2808)
    v = r.generic('DlgObjectProps')
    f = flags_of(v)
    for bit in (1, 2, 4):
        if f & bit: v['props%d' % bit] = r.read('PropertySet')
    return v


def read_dlg_vis_conditions(r, t):
    # DlgVisibilityConditions::MetaOperation_Serialize 0x2d6d44: members, then a Rule when
    # mFlags bit 0 (HasVisRule)
    v = r.generic('DlgVisibilityConditions')
    if flags_of(v) & 1: v['rule'] = r.read('Rule')
    return v


def read_dlg_node_exchange(r, t):
    # DlgNodeExchange::MetaOperation_Serialize 0x3056cc: members, then by DlgNode.mFlags:
    # bit 0 NoteCollection, bit 1 DlgLineCollection
    v = r.generic('DlgNodeExchange')
    base = v.get('Baseclass_DlgNode', {})
    f = flags_of(base) if isinstance(base, dict) else 0
    if f & 1: v['notes'] = r.read('NoteCollection')
    if f & 2: v['lines'] = r.read('DlgLineCollection')
    return v


def read_voice_data(r, t):
    # VoiceData::MetaOperation_Serialize 0x279598: the members; the Speex packets
    # (mAllPacketsSize bytes, at mPacketPositions) follow and are read later (GetPCMPacket)
    v = r.generic('VoiceData')
    n = v['mAllPacketsSize']
    if n < 0 or r.p + n > len(r.d): raise r.error('bad VoiceData packet size %d' % n)
    v['packets'] = r.d[r.p:r.p + n]
    r.p += n
    return v


CUSTOM = {
    'VoiceData': read_voice_data,
    'DialogResource': read_dialog_resource,
    'DialogBase': read_dialog_base,
    'NoteCollection': read_note_collection,
    'Note': read_note,
    'Dlg': read_dlg,
    'DlgChildSet': read_dlg_child_set,
    'DlgConditionSet': read_dlg_condition_set,
    'DlgObjectProps': read_dlg_object_props,
    'DlgVisibilityConditions': read_dlg_vis_conditions,
    'DlgNodeExchange': read_dlg_node_exchange,
}

# Classes with their own Serialize that were checked to be generic + bookkeeping:
#   DialogBranch 0x280f54, DialogExchange 0x28d460, DialogItem 0x298944, DialogLine 0x2a16b0,
#   Rule 0x3326b4, StyleGuideRef 0x25ecdc, LanguageDB 0x3c558c, LanguageDatabase 0x3bf3b4,
#   LanguageResource 0x3c0320, LanguageResourceProxy 0x3c5178, TaskOwner 0x417cd0,
#   DlgNode 0x2ffa38, DlgNodeChore 0x3035bc, DlgObjectPropsOwner 0x2d300c,
#   DlgObjectPropsMap::GroupDefinition 0x2d34b0.
GENERIC = {'DialogBranch', 'DialogExchange', 'DialogItem', 'DialogLine', 'Rule', 'StyleGuideRef',
           'LanguageDB', 'LanguageDatabase', 'LanguageResource', 'LanguageResourceProxy',
           'TaskOwner', 'DlgNode', 'DlgNodeChore', 'DlgObjectPropsOwner',
           'DlgObjectPropsMap::GroupDefinition'}

TOP = {'.dlg': 'DialogResource', '.dlog': 'Dlg', '.landb': 'LanguageDB', '.langdb': 'LanguageDatabase',
       '.vox': 'VoiceData'}


def install(schema, custom, generic_ok, top):
    for t, m in EXTRA_MEMBERS.items():
        if not schema.members.get(t): schema.members[t] = m
    custom.update(CUSTOM)
    generic_ok.update(GENERIC)
    top.update(TOP)

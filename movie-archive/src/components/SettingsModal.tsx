import React, { useState, useEffect } from 'react';
import { X, Plus, Trash2, Link as LinkIcon, AlertCircle, User, Loader2, Check } from 'lucide-react';
import { nip19 } from 'nostr-tools';
import { nostrService, DEFAULT_NPUBS } from '../services/nostr';
import type { Source } from '../App';

interface SettingsModalProps {
    sources: Source[];
    onClose: () => void;
    onUpdate: (newSources: Source[]) => void;
}

export const SettingsModal: React.FC<SettingsModalProps> = ({ sources, onClose, onUpdate }) => {
    const [currentSources, setCurrentSources] = useState<Source[]>(sources);
    const [profiles, setProfiles] = useState<Map<string, any>>(new Map());
    const [newNpub, setNewNpub] = useState('');
    const [error, setError] = useState<string | null>(null);
    const [loadingProfiles, setLoadingProfiles] = useState(false);
    const [confirmDelete, setConfirmDelete] = useState<string | null>(null);
    const [confirmReset, setConfirmReset] = useState(false);

    useEffect(() => {
        const loadProfiles = async () => {
            setLoadingProfiles(true);
            try {
                const npubs = currentSources.map(s => s.npub);
                const pubkeys = nostrService.getPubkeys(npubs);
                const profileMap = await nostrService.fetchProfiles(pubkeys);
                setProfiles(profileMap);
            } finally {
                setLoadingProfiles(false);
            }
        };
        loadProfiles();
    }, [currentSources]);

    const handleAddNpub = async () => {
        setError(null);
        const trimmed = newNpub.trim();
        if (!trimmed) return;

        try {
            const decoded = nip19.decode(trimmed);
            if (decoded.type !== 'npub') {
                setError('Please enter a valid npub');
                return;
            }
            if (currentSources.find(s => s.npub === trimmed)) {
                setError('This npub is already in your list');
                return;
            }

            const pubkey = decoded.data as string;
            const profile = await nostrService.fetchProfile(pubkey);

            const updated = [...currentSources, { npub: trimmed, enabled: true }];
            setCurrentSources(updated);

            if (profile) {
                setProfiles(prev => new Map(prev).set(pubkey, profile));
            }

            setNewNpub('');
        } catch (e) {
            setError('Invalid npub format');
        }
    };

    const handleToggleSource = (npub: string) => {
        const updated = currentSources.map(s =>
            s.npub === npub ? { ...s, enabled: !s.enabled } : s
        );
        setCurrentSources(updated);
    };

    const handleRemoveSource = (npubToRemove: string) => {
        const updated = currentSources.filter(s => s.npub !== npubToRemove);
        setCurrentSources(updated);
        setConfirmDelete(null);
    };

    const handleReset = () => {
        const defaults = DEFAULT_NPUBS.map(npub => ({ npub, enabled: true }));
        setCurrentSources(defaults);
        setConfirmReset(false);
    };

    const handleSave = () => {
        onUpdate(currentSources);
        onClose();
    };

    return (
        <div className="fixed inset-0 z-[100] flex items-center justify-center px-4">
            {/* Backdrop */}
            <div
                className="absolute inset-0 bg-black/80 backdrop-blur-sm transition-opacity"
                onClick={onClose}
            />

            {/* Modal Content */}
            <div className="relative w-full max-w-lg bg-[#0a0a0a]/90 backdrop-blur-2xl border border-white/10 rounded-3xl shadow-2xl overflow-hidden flex flex-col max-h-[80vh]">
                <div className="px-8 py-6 border-b border-white/5 flex items-center justify-between bg-white/5">
                    <div>
                        <h2 className="text-xl font-bold text-white">Source Settings</h2>
                        <p className="text-sm text-gray-400 mt-1">Manage movie curators by their npub</p>
                    </div>
                    <button onClick={onClose} className="p-2 hover:bg-white/10 rounded-full transition-colors">
                        <X size={20} className="text-gray-400" />
                    </button>
                </div>

                <div className="flex-1 overflow-y-auto p-8 space-y-6">
                    {/* Add New Npub */}
                    <div className="space-y-3">
                        <label className="text-sm font-medium text-gray-300">Add New Curator</label>
                        <div className="flex gap-2">
                            <div className="relative flex-1">
                                <LinkIcon className="absolute left-3 top-1/2 -translate-y-1/2 text-gray-500" size={16} />
                                <input
                                    type="text"
                                    placeholder="npub1..."
                                    value={newNpub}
                                    onChange={(e) => { setNewNpub(e.target.value); setError(null); }}
                                    className="w-full bg-white/5 border border-white/10 rounded-xl py-2.5 pl-10 pr-4 text-sm focus:outline-none focus:ring-2 focus:ring-cyan-500/50 transition-all placeholder:text-gray-600"
                                />
                            </div>
                            <button
                                onClick={handleAddNpub}
                                className="px-4 py-2.5 bg-cyan-600/20 hover:bg-cyan-600/30 text-cyan-400 rounded-xl transition-all border border-cyan-500/20 flex items-center gap-2 font-medium min-w-[80px] justify-center"
                            >
                                <Plus size={18} />
                                Add
                            </button>
                        </div>
                        {error && (
                            <div className="flex items-center gap-2 text-red-400 text-xs animate-in fade-in slide-in-from-top-1">
                                <AlertCircle size={14} />
                                {error}
                            </div>
                        )}
                    </div>

                    {/* Npub List */}
                    <div className="space-y-3">
                        <div className="flex items-center justify-between">
                            <label className="text-sm font-medium text-gray-300">Active Sources ({currentSources.length})</label>
                            {loadingProfiles && <Loader2 className="animate-spin text-cyan-400" size={14} />}
                        </div>
                        <div className="space-y-2">
                            {currentSources.length === 0 ? (
                                <p className="text-center py-8 text-gray-500 text-sm border-2 border-dashed border-white/5 rounded-2xl">
                                    No sources added yet.
                                </p>
                            ) : (
                                currentSources.map((source) => {
                                    const { npub, enabled } = source;
                                    let pubkey = '';
                                    try { pubkey = nip19.decode(npub).data as string; } catch (e) { }
                                    const profile = profiles.get(pubkey);
                                    const name = profile?.display_name || profile?.name || 'Unknown Curator';
                                    const picture = profile?.picture;
                                    const isConfirming = confirmDelete === npub;

                                    return (
                                        <div key={npub} className={`flex items-center justify-between p-3 bg-white/5 border rounded-2xl group transition-all ${enabled ? 'border-white/5 opacity-100' : 'border-transparent opacity-50'}`}>
                                            <div className="flex items-center gap-3 flex-1 min-w-0 pr-4">
                                                {/* Checkbox */}
                                                <button
                                                    onClick={() => handleToggleSource(npub)}
                                                    className={`w-6 h-6 rounded-lg border flex-shrink-0 flex items-center justify-center transition-all ${enabled ? 'bg-cyan-500 border-cyan-500 text-black shadow-lg shadow-cyan-500/20' : 'border-white/20 hover:border-white/40'}`}
                                                >
                                                    {enabled && <Check size={14} strokeWidth={3} />}
                                                </button>

                                                <div className="w-10 h-10 rounded-full bg-white/5 border border-white/10 overflow-hidden flex-shrink-0 flex items-center justify-center">
                                                    {picture ? (
                                                        <img src={picture} alt={name} className="w-full h-full object-cover" />
                                                    ) : (
                                                        <User size={18} className="text-gray-600" />
                                                    )}
                                                </div>
                                                <div className="min-w-0">
                                                    <p className={`text-sm font-bold truncate ${enabled ? 'text-white' : 'text-gray-500'}`}>{name}</p>
                                                    <p className="text-[10px] text-gray-500 font-mono truncate">{npub}</p>
                                                </div>
                                            </div>

                                            <div className="flex items-center gap-1">
                                                {isConfirming ? (
                                                    <div className="flex items-center gap-1 animate-in slide-in-from-right-2">
                                                        <button
                                                            onClick={() => handleRemoveSource(npub)}
                                                            className="px-3 py-1.5 bg-red-500 text-white text-xs font-bold rounded-lg hover:bg-red-600 shadow-lg shadow-red-500/20 transition-all active:scale-95"
                                                        >
                                                            Delete
                                                        </button>
                                                        <button
                                                            onClick={() => setConfirmDelete(null)}
                                                            className="px-3 py-1.5 bg-white/10 text-white text-xs font-medium rounded-lg hover:bg-white/20 transition-all active:scale-95"
                                                        >
                                                            Cancel
                                                        </button>
                                                    </div>
                                                ) : (
                                                    <button
                                                        onClick={() => setConfirmDelete(npub)}
                                                        className="p-2 text-red-500/70 hover:text-red-500 hover:bg-red-500/10 rounded-xl transition-all opacity-0 group-hover:opacity-100"
                                                        title="Delete Source"
                                                    >
                                                        <Trash2 size={16} />
                                                    </button>
                                                )}
                                            </div>
                                        </div>
                                    );
                                })
                            )}
                        </div>
                    </div>
                </div>

                <div className="px-8 py-6 border-t border-white/5 bg-[#121212]/50 flex flex-col gap-4">
                    <div className="flex gap-3">
                        <button
                            onClick={handleSave}
                            className="flex-1 py-3 bg-gradient-to-tr from-cyan-400 to-blue-500 text-black font-bold rounded-xl shadow-lg shadow-cyan-500/20 hover:shadow-cyan-500/40 hover:scale-[1.02] active:scale-95 transition-all text-sm"
                        >
                            Save Changes
                        </button>
                        <button
                            onClick={onClose}
                            className="px-6 py-3 bg-white/5 hover:bg-white/10 text-white font-medium rounded-xl transition-all text-sm active:scale-95"
                        >
                            Cancel
                        </button>
                    </div>

                    <div className="flex justify-center border-t border-white/5 pt-4">
                        {confirmReset ? (
                            <div className="flex items-center gap-3 animate-in slide-in-from-bottom-2">
                                <span className="text-xs text-red-400 font-bold uppercase tracking-wider">Reset all settings?</span>
                                <button
                                    onClick={handleReset}
                                    className="px-4 py-1.5 bg-red-500 text-white text-xs font-bold rounded-lg hover:bg-red-600 shadow-lg shadow-red-500/20 transition-all active:scale-95"
                                >
                                    Confirm Reset
                                </button>
                                <button
                                    onClick={() => setConfirmReset(false)}
                                    className="px-4 py-1.5 bg-white/10 text-white text-xs font-medium rounded-lg hover:bg-white/20 transition-all active:scale-95"
                                >
                                    Back
                                </button>
                            </div>
                        ) : (
                            <button
                                onClick={() => setConfirmReset(true)}
                                className="text-[11px] text-gray-500 hover:text-red-400 font-bold uppercase tracking-widest px-4 py-2 hover:bg-red-500/5 rounded-lg transition-all border border-transparent hover:border-red-500/20"
                            >
                                Reset to Default Curators
                            </button>
                        )}
                    </div>
                </div>
            </div>
        </div>
    );
};

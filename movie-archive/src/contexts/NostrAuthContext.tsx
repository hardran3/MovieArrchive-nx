import { createContext, useContext, useState, useEffect, type ReactNode } from 'react';
import { nip19 } from 'nostr-tools';

interface NostrWindow {
    getPublicKey: () => Promise<string>;
    signEvent: (event: any) => Promise<any>;
}

declare global {
    interface Window {
        nostr?: NostrWindow;
    }
}

interface NostrAuthContextType {
    pubkey: string | null;
    npub: string | null;
    isExtensionAvailable: boolean;
    login: () => Promise<void>;
    logout: () => void;
    signEvent: (event: any) => Promise<any>;
}

const NostrAuthContext = createContext<NostrAuthContextType | undefined>(undefined);

export function NostrAuthProvider({ children }: { children: ReactNode }) {
    const [pubkey, setPubkey] = useState<string | null>(null);
    const [isExtensionAvailable, setIsExtensionAvailable] = useState(false);

    useEffect(() => {
        // 1. Always attempt to load raw session first (for UI)
        const savedPubkey = localStorage.getItem('movie_archive_pubkey');
        if (savedPubkey) {
            setPubkey(savedPubkey);
        }

        // 2. Check for extension availability
        const checkExtension = () => {
            if (window.nostr) {
                setIsExtensionAvailable(true);
            } else {
                // Poll for a bit in case extension loads late
                let attempts = 0;
                const interval = setInterval(() => {
                    attempts++;
                    if (window.nostr) {
                        setIsExtensionAvailable(true);
                        clearInterval(interval);
                    }
                    if (attempts > 10) clearInterval(interval); // Stop after 1s (10 * 100ms)
                }, 100);
            }
        };

        checkExtension();
        window.addEventListener('load', checkExtension);
        return () => window.removeEventListener('load', checkExtension);
    }, []);

    const login = async () => {
        if (!window.nostr) {
            alert('Nostr extension (like Alby or nos2x) not found!');
            return;
        }
        try {
            const pk = await window.nostr.getPublicKey();
            setPubkey(pk);
            localStorage.setItem('movie_archive_pubkey', pk);
        } catch (e) {
            console.error('Login failed', e);
        }
    };

    const logout = () => {
        setPubkey(null);
        localStorage.removeItem('movie_archive_pubkey');
    };

    const signEvent = async (event: any) => {
        if (!window.nostr) throw new Error('No extension');
        return window.nostr.signEvent(event);
    };

    const npub = pubkey ? nip19.npubEncode(pubkey) : null;

    return (
        <NostrAuthContext.Provider value={{ pubkey, npub, isExtensionAvailable, login, logout, signEvent }}>
            {children}
        </NostrAuthContext.Provider>
    );
}

export function useNostrAuth() {
    const context = useContext(NostrAuthContext);
    if (context === undefined) {
        throw new Error('useNostrAuth must be used within a NostrAuthProvider');
    }
    return context;
}

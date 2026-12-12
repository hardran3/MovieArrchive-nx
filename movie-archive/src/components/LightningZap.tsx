import { useState, useEffect } from 'react';
import { X, Zap, ChevronRight, Loader2, Sparkles, AlertCircle } from 'lucide-react';
import { QRCodeSVG } from 'qrcode.react';
import clsx from 'clsx';
import type { Movie } from '../types';
import { useNostrAuth } from '../contexts/NostrAuthContext';
import { nostrService } from '../services/nostr';

interface LightningZapProps {
    onClose: () => void;
    lnAddress: string;
    movie?: Movie;
    onZapSuccess?: (amount: number) => void;
}

export function LightningZap({ onClose, lnAddress, movie, onZapSuccess }: LightningZapProps) {
    const [step, setStep] = useState<'amount' | 'qr'>('amount');
    const [amount, setAmount] = useState<number | string>(500);
    const [invoice, setInvoice] = useState<string | null>(null);
    const [isLoading, setIsLoading] = useState(false);
    const [error, setError] = useState<string | null>(null);

    const { signEvent, pubkey } = useNostrAuth();

    const amounts = [250, 500, 1000];

    const handleCustomAmount = (val: string) => {
        setAmount(val);
    };

    const getInvoice = async () => {
        setIsLoading(true);
        setError(null);
        try {
            let pr: string | null = null;
            const amountSats = Number(amount);

            if (movie && pubkey) {
                // If we have a movie and are logged in, do a REAL Zap (NIP-57)
                pr = await nostrService.getZapInvoice(movie, amountSats, signEvent);
                if (!pr) throw new Error('Failed to get zap invoice from curator wallet');
            } else {
                // Fallback: Generic LNURL-pay (Anon donation)
                pr = await nostrService.getLightningInvoice(lnAddress, amountSats);
                if (!pr) throw new Error('Failed to get lightning invoice');
            }

            setInvoice(pr);
            setStep('qr');
        } catch (err: any) {
            console.error(err);
            setError(err.message || "Failed to generate invoice. Please try again.");
        } finally {
            setIsLoading(false);
        }
    };

    // Listen for zap receipt when invoice is active
    // Listen for zap receipt when invoice is active
    useEffect(() => {
        if (!invoice || !movie || !onZapSuccess) return;

        console.log("Listening for zap receipts for movie:", movie.title);
        const sub = nostrService.subscribeToZapReceipt(movie.id, (sats) => {
            console.log("Zap confirmed:", sats);
            onZapSuccess(sats);
            onClose();
        });

        return () => {
            sub.close();
        };
    }, [invoice, movie, onZapSuccess, onClose]);

    return (
        <div className="fixed inset-0 z-[100] flex items-center justify-center bg-black/80 backdrop-blur-md p-4 animate-in fade-in duration-300">
            <div className="relative w-full max-w-md bg-zinc-900/90 rounded-3xl shadow-2xl overflow-hidden border border-white/10 ring-1 ring-white/10 flex flex-col">
                {/* Header */}
                <div className="p-6 border-b border-white/5 flex items-center justify-between bg-gradient-to-r from-yellow-500/10 to-transparent">
                    <div className="flex items-center gap-3">
                        {movie?.curator?.picture ? (
                            <img
                                src={movie.curator.picture}
                                alt={movie.curator.name}
                                className="w-10 h-10 rounded-full object-cover border border-yellow-500/30"
                            />
                        ) : (
                            <div className="p-2 rounded-xl bg-yellow-500/20 text-yellow-500">
                                <Zap size={24} fill="currentColor" />
                            </div>
                        )}
                        <div>
                            <h2 className="text-xl font-bold text-white">
                                {movie?.curator?.name ? `Zap ${movie.curator.name}` : 'Support the Archive'}
                            </h2>
                            <p className="text-xs text-gray-400">Send sats via Lightning</p>
                        </div>
                    </div>
                    <button
                        onClick={onClose}
                        className="p-2 rounded-full hover:bg-white/10 text-gray-400 hover:text-white transition-colors"
                    >
                        <X size={20} />
                    </button>
                </div>

                {/* Content */}
                <div className="p-8 flex-1">
                    {step === 'amount' ? (
                        <div className="space-y-6">
                            <div className="grid grid-cols-3 gap-3">
                                {amounts.map((a) => (
                                    <button
                                        key={a}
                                        onClick={() => setAmount(a)}
                                        className={clsx(
                                            "py-3 rounded-2xl border transition-all duration-300 font-bold",
                                            amount === a
                                                ? "bg-yellow-500 border-yellow-500 text-black shadow-lg shadow-yellow-500/30 outline-none"
                                                : "bg-white/5 border-white/10 text-white hover:bg-white/10"
                                        )}
                                    >
                                        {a}
                                    </button>
                                ))}
                            </div>

                            <div className="relative">
                                <input
                                    type="number"
                                    placeholder="Custom amount..."
                                    value={amounts.includes(Number(amount)) ? '' : amount}
                                    onChange={(e) => handleCustomAmount(e.target.value)}
                                    className="w-full bg-white/5 border border-white/10 rounded-2xl py-4 px-5 text-white focus:outline-none focus:ring-2 focus:ring-yellow-500/50 transition-all placeholder:text-gray-600"
                                />
                                <span className="absolute right-5 top-1/2 -translate-y-1/2 text-gray-500 font-medium">sats</span>
                            </div>

                            {error && <p className="text-red-400 text-sm text-center">{error}</p>}

                            {!pubkey && movie && (
                                <div className="flex items-center gap-2 p-3 rounded-xl bg-blue-500/10 border border-blue-500/20 text-blue-300 text-xs">
                                    <AlertCircle size={16} className="shrink-0" />
                                    <span>Login to send a verified Zap! Currently sending anonymously.</span>
                                </div>
                            )}

                            <button
                                disabled={!amount || isLoading}
                                onClick={getInvoice}
                                className="w-full bg-gradient-to-r from-yellow-400 to-yellow-600 text-black py-4 rounded-2xl font-bold flex items-center justify-center gap-2 hover:from-yellow-300 hover:to-yellow-500 disabled:opacity-50 disabled:cursor-not-allowed transition-all shadow-xl shadow-yellow-500/20 group"
                            >
                                {isLoading ? (
                                    <Loader2 className="animate-spin" size={20} />
                                ) : (
                                    <>
                                        Generate Invoice
                                        <ChevronRight size={20} className="group-hover:translate-x-1 transition-transform" />
                                    </>
                                )}
                            </button>
                        </div>
                    ) : (
                        <div className="flex flex-col items-center space-y-8 animate-in zoom-in-95 duration-300">
                            <div className="p-5 bg-white rounded-3xl shadow-2xl relative group">
                                {invoice && (
                                    <a href={`lightning:${invoice}`} className="block">
                                        <QRCodeSVG
                                            value={invoice.toUpperCase()}
                                            size={220}
                                            level="M"
                                            includeMargin={false}
                                        />
                                    </a>
                                )}
                                <div className="absolute inset-0 flex items-center justify-center opacity-0 group-hover:opacity-100 transition-opacity bg-white/20 backdrop-blur-[1px] pointer-events-none">
                                    <div className="bg-black text-white px-4 py-2 rounded-full text-sm font-bold shadow-xl border border-white/10">
                                        Click to open wallet
                                    </div>
                                </div>
                            </div>

                            <div className="w-full space-y-4">
                                <a
                                    href={`lightning:${invoice}`}
                                    className="w-full bg-white/10 border border-white/10 text-white p-4 rounded-2xl text-center font-medium hover:bg-white/20 transition-all flex items-center justify-center gap-2 truncate"
                                >
                                    <Sparkles size={18} className="text-yellow-500" />
                                    Open in Wallet
                                </a>

                                <button
                                    onClick={() => setStep('amount')}
                                    className="w-full text-gray-400 hover:text-white transition-colors text-sm font-medium"
                                >
                                    Back to amount selection
                                </button>
                            </div>
                        </div>
                    )}
                </div>

                {/* Footer */}
                <div className="p-4 bg-black/40 border-t border-white/5 text-center">
                    <p className="text-[10px] text-gray-500 uppercase tracking-widest font-bold">
                        Powered by Lightning Network
                    </p>
                </div>
            </div>
        </div>
    );
}

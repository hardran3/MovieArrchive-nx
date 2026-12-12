import { useState, useRef, useEffect } from 'react';
import { createPortal } from 'react-dom';
import { Play, X, Film, Heart, Zap, Popcorn } from 'lucide-react';
import type { Movie } from '../types';
import clsx from 'clsx';
import { LightningZap } from './LightningZap';
import { useNostrAuth } from '../contexts/NostrAuthContext';
import { nostrService } from '../services/nostr';

interface MovieCardProps {
    movie: Movie;
}

export function MovieCard({ movie }: MovieCardProps) {
    const [isPlaying, setIsPlaying] = useState(false);
    const [showControls, setShowControls] = useState(true);
    const [isLoading, setIsLoading] = useState(true);
    const [showZapModal, setShowZapModal] = useState(false);
    const [localLikes, setLocalLikes] = useState(movie.likes || 0);
    const [localUserReaction, setLocalUserReaction] = useState(movie.userReaction);
    const [localZapAmount, setLocalZapAmount] = useState(movie.zapAmount || 0);
    const [isLiking, setIsLiking] = useState(false);
    const controlTimeoutRef = useRef<any>(null);

    const { pubkey, signEvent } = useNostrAuth();

    const handleMouseMove = () => {
        setShowControls(true);
        if (controlTimeoutRef.current) clearTimeout(controlTimeoutRef.current);
        controlTimeoutRef.current = setTimeout(() => {
            setShowControls(false);
        }, 3000);
    };

    useEffect(() => {
        setLocalLikes(movie.likes || 0);
        setLocalUserReaction(movie.userReaction);
        setLocalZapAmount(movie.zapAmount || 0);
    }, [movie.likes, movie.zapAmount, movie.userReaction]);

    useEffect(() => {
        return () => {
            if (controlTimeoutRef.current) clearTimeout(controlTimeoutRef.current);
        };
    }, []);

    const handleLike = async (e: React.MouseEvent) => {
        e.stopPropagation();
        if (!pubkey) {
            alert("Please login to like this movie!");
            return;
        }
        if (isLiking) return;

        try {
            setIsLiking(true);
            await nostrService.publishReaction(movie, signEvent);
            setLocalLikes(prev => prev + 1);
            setLocalUserReaction('🍿');
        } catch (error) {
            console.error(error);
            alert("Failed to sign reaction");
        } finally {
            setIsLiking(false);
        }
    };

    const handleZapClick = (e: React.MouseEvent) => {
        e.stopPropagation();
        if (!movie.curator?.lud16) return;
        setShowZapModal(true);
    };

    const handleZapSuccess = (amountSats: number) => {
        setLocalZapAmount(prev => prev + amountSats);
    };

    return (
        <>
            <div
                className={clsx(
                    "group relative flex flex-col cursor-pointer transition-all duration-300",
                    "w-full"
                )}
                onClick={() => {
                    setIsPlaying(true);
                    setShowControls(true);
                    setIsLoading(true);
                }}
            >
                {/* Image Container */}
                <div className="relative w-full overflow-hidden rounded-lg shadow-lg border border-white/5 bg-black flex items-center justify-center aspect-[2/3]">
                    {movie.coverImage.includes('placehold.co') ? (
                        <div className="w-full h-full bg-gradient-to-br from-gray-900 via-cyan-950 to-black flex items-center justify-center p-6 text-center">
                            <Film className="absolute top-4 left-4 text-cyan-500/20" size={40} />
                            <h3 className="text-lg font-bold text-cyan-100/40 uppercase tracking-widest leading-tight">
                                {movie.title}
                            </h3>
                            <div className="absolute bottom-4 right-4 text-[10px] text-cyan-500/20 font-mono tracking-tighter">
                                CINEMA ARCHIVE
                            </div>
                        </div>
                    ) : (
                        <img
                            src={movie.coverImage}
                            alt={`${movie.title} cover`}
                            className="w-full h-full object-contain transition-transform duration-500 group-hover:scale-110"
                            loading="lazy"
                        />
                    )}

                    {/* Play Button Overlay on Hover */}
                    <div className="absolute inset-0 bg-black/20 opacity-0 group-hover:opacity-100 transition-opacity duration-300 flex items-center justify-center">
                        <div className="p-3 rounded-full bg-cyan-400 text-black shadow-lg shadow-cyan-400/50 transform scale-50 group-hover:scale-100 transition-transform duration-300">
                            <Play fill="currentColor" size={24} />
                        </div>
                    </div>
                </div>

                {/* Info Underneath */}
                <div className="mt-3 text-center px-1">
                    <h3 className="text-sm font-semibold text-white line-clamp-2 leading-tight group-hover:text-cyan-400 transition-colors">
                        {movie.title}
                    </h3>
                    <div className="flex items-center justify-center gap-3 mt-1 mb-2 text-xs font-medium text-gray-500">
                        <span>{movie.year}</span>
                    </div>

                    {/* Touch-Friendly Action Bar */}
                    <div className="flex items-center justify-between gap-1 mt-1 bg-white/5 rounded-lg p-1 border border-white/5">
                        {/* Interactive Like Button */}
                        <button
                            onClick={handleLike}
                            className={clsx(
                                "flex-1 flex items-center justify-center gap-2 py-2 rounded-md transition-all active:scale-95 touch-manipulation",
                                isLiking || localLikes > 0 ? "text-pink-500 bg-pink-500/10 hover:bg-pink-500/20" : "text-gray-400 hover:text-white hover:bg-white/10"
                            )}
                            title="Like (Sends 🍿)"
                        >
                            {localUserReaction ? (
                                <span className="text-lg leading-none select-none">🍿</span>
                            ) : localLikes > 0 || isLiking ? (
                                <Popcorn size={18} className={clsx(isLiking && "animate-bounce")} />
                            ) : (
                                <Heart size={18} />
                            )}
                            <span className="font-bold text-sm">{localLikes > 0 ? localLikes : 'Like'}</span>
                        </button>

                        <div className="w-px h-6 bg-white/10" />

                        {/* Zap Button */}
                        <button
                            onClick={handleZapClick}
                            disabled={!movie.curator?.lud16}
                            className={clsx(
                                "flex-1 flex items-center justify-center gap-2 py-2 rounded-md transition-all active:scale-95 touch-manipulation",
                                localZapAmount > 0 ? "text-yellow-500 bg-yellow-500/10 hover:bg-yellow-500/20" : "text-gray-400 hover:text-yellow-400 hover:bg-yellow-500/10",
                                !movie.curator?.lud16 && "opacity-30 cursor-not-allowed"
                            )}
                            title={movie.curator?.lud16 ? `Zap ${movie.curator.name}` : "No Lightning Address"}
                        >
                            <Zap size={18} fill={localZapAmount > 0 ? "currentColor" : "none"} />
                            <span className="font-bold text-sm">
                                {localZapAmount > 0
                                    ? (localZapAmount >= 1000 ? `${(localZapAmount / 1000).toFixed(1)}k` : localZapAmount)
                                    : 'Zap'}
                            </span>
                        </button>
                    </div>
                </div>
            </div>

            {/* Video Modal */}
            {isPlaying && (
                <div
                    className={clsx(
                        "fixed inset-0 z-50 flex items-center justify-center bg-black/90 backdrop-blur-xl p-4 animate-in fade-in duration-200",
                        !showControls && "cursor-none"
                    )}
                    onMouseMove={handleMouseMove}
                >
                    <div className="relative w-full max-w-5xl aspect-video bg-black rounded-2xl shadow-2xl shadow-cyan-500/20 overflow-hidden border border-white/10 ring-1 ring-white/10">
                        {isLoading && (
                            <div className="absolute inset-0 flex items-center justify-center bg-black/60 z-20 transition-opacity duration-500">
                                <div className="w-12 h-12 border-4 border-cyan-400/20 border-t-cyan-400 rounded-full animate-spin" />
                            </div>
                        )}

                        <button
                            onClick={(e) => { e.stopPropagation(); setIsPlaying(false); }}
                            className={clsx(
                                "absolute top-4 right-4 z-[60] p-2 rounded-full bg-black/50 text-white hover:bg-white/20 transition-all duration-300 backdrop-blur-md",
                                showControls ? "opacity-100 translate-y-0" : "opacity-0 -translate-y-2 pointer-events-none"
                            )}
                        >
                            <X size={24} />
                        </button>

                        {movie.videoType === 'youtube' ? (
                            <iframe
                                src={movie.videoUrl}
                                className="w-full h-full border-none bg-black"
                                allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture; web-share"
                                allowFullScreen
                                onLoad={() => setIsLoading(false)}
                            />
                        ) : (
                            <video
                                controls
                                autoPlay
                                className="w-full h-full object-contain bg-black"
                                style={{ colorScheme: 'dark' }}
                                onCanPlay={() => setIsLoading(false)}
                                onWaiting={() => setIsLoading(true)}
                            >
                                <source src={movie.videoUrl} type="video/mp4" />
                                Your browser does not support the video tag.
                            </video>
                        )}

                        {/* Curator Info Overlay */}
                        {movie.curator && (
                            <div className={clsx(
                                "absolute top-4 left-4 z-[60] flex items-center gap-3 bg-black/60 backdrop-blur-md p-2 pr-4 rounded-full border border-white/10 transition-all duration-300 hover:bg-black/80",
                                showControls ? "opacity-100 translate-y-0" : "opacity-0 -translate-y-2 pointer-events-none"
                            )}>
                                {movie.curator.picture ? (
                                    <img
                                        src={movie.curator.picture}
                                        alt={movie.curator.name}
                                        className="w-10 h-10 rounded-full object-cover border border-cyan-500/30"
                                    />
                                ) : (
                                    <div className="w-10 h-10 rounded-full bg-cyan-900/50 flex items-center justify-center border border-cyan-500/30">
                                        <span className="text-cyan-400 font-bold text-lg">
                                            {(movie.curator.name || "?")[0].toUpperCase()}
                                        </span>
                                    </div>
                                )}

                                <div className="flex flex-col">
                                    <span className="text-xs text-gray-400 font-medium">Curated by</span>
                                    <span className="text-sm text-white font-semibold truncate max-w-[120px]">
                                        {movie.curator.name || "Anonymous"}
                                    </span>
                                </div>

                                {movie.curator.lud16 && (
                                    <>
                                        <button
                                            onClick={handleZapClick}
                                            className="ml-2 bg-yellow-500/20 hover:bg-yellow-500/30 text-yellow-500 p-2 rounded-full border border-yellow-500/30 transition-colors group cursor-pointer"
                                            title={`Zap ${movie.curator.name} (${movie.curator.lud16})`}
                                        >
                                            <svg
                                                xmlns="http://www.w3.org/2000/svg"
                                                width="16"
                                                height="16"
                                                viewBox="0 0 24 24"
                                                fill="currentColor"
                                                stroke="currentColor"
                                                strokeWidth="2"
                                                strokeLinecap="round"
                                                strokeLinejoin="round"
                                                className="group-hover:scale-110 transition-transform"
                                            >
                                                <polygon points="13 2 3 14 12 14 11 22 21 10 12 10 13 2" />
                                            </svg>
                                        </button>


                                    </>
                                )}
                            </div>
                        )}
                    </div>
                </div>
            )}
            {showZapModal && movie.curator?.lud16 && createPortal(
                <div className="fixed inset-0 z-[100]" onClick={(e) => e.stopPropagation()}>
                    <LightningZap
                        onClose={() => setShowZapModal(false)}
                        lnAddress={movie.curator.lud16}
                        movie={movie}
                        onZapSuccess={handleZapSuccess}
                    />
                </div>,
                document.body
            )}
        </>
    );
}

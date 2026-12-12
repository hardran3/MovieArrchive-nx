import { useState, useEffect, useMemo } from 'react';
import { nostrService, DEFAULT_NPUBS } from './services/nostr';
import type { Movie, SortOption } from './types';
import { MovieCard } from './components/MovieCard';
import { LightningZap } from './components/LightningZap';
import { Film, Search, Loader2, Zap, Clock, ArrowDownAZ, Calendar, Filter, ChevronDown, Settings, User, LogOut, Heart } from 'lucide-react';
import { SettingsModal } from './components/SettingsModal';
import { NostrAuthProvider, useNostrAuth } from './contexts/NostrAuthContext';

export interface Source {
  npub: string;
  enabled: boolean;
}

// Custom Hook for App Logic
function useAppLogic(pubkey: string | null) {
  const [movies, setMovies] = useState<Movie[]>(() => {
    // 1. Cache-First: Try to load from local storage
    try {
      const saved = localStorage.getItem('movie_archive_data_v2');
      if (saved) {
        const parsed = JSON.parse(saved);
        // Strip social data to avoid "jumping" UI states - user wants fresh data only
        return parsed; // Return full cached object including likes/zaps
      }
      return [];
    } catch (e) {
      console.warn("Failed to load cached movies", e);
      return [];
    }
  });
  const lastSourcesRef = useMemo(() => ({ value: '' }), []); // Track sources to avoid redundant fetches
  // 2. Only show full loading spinner if we have NO movies
  const [loading, setLoading] = useState(movies.length === 0);
  const [backgroundUpdating, setBackgroundUpdating] = useState(false);
  const [selectedGenre, setSelectedGenre] = useState<string>('All');
  const [searchQuery, setSearchQuery] = useState('');
  const [showZapModal, setShowZapModal] = useState(false);
  const [sortBy, setSortBy] = useState<SortOption>('uploadDate');
  const [isSearchVisible, setIsSearchVisible] = useState(false);
  const [showSettings, setShowSettings] = useState(false);
  const [isValidating, setIsValidating] = useState(false);
  const [sources, setSources] = useState<Source[]>(() => {
    const saved = localStorage.getItem('movie_archive_npubs');
    if (saved) {
      try {
        const parsed = JSON.parse(saved);
        if (Array.isArray(parsed) && typeof parsed[0] === 'string') {
          return parsed.map(npub => ({ npub, enabled: true }));
        }
        return parsed;
      } catch (e) {
        console.error("Failed to parse saved npubs", e);
      }
    }
    return DEFAULT_NPUBS.map(npub => ({ npub, enabled: true }));
  });

  useEffect(() => {
    let isCancelled = false;
    const loadData = async () => {
      try {
        const enabledNpubs = sources.filter(s => s.enabled).map(s => s.npub);
        const currentSourcesJson = JSON.stringify(enabledNpubs);


        // 1. PHASE 1: Immediate Enhancement of Cached Data
        if (movies.length > 0) {
          // A. Bulk Profile Refresh (Fixes Zap Buttons)
          nostrService.enrichMoviesWithProfiles(movies).then(enriched => {
            if (!isCancelled) {
              // Merge enriched curators back into state without losing social stats if they engaged
              setMovies(current => current.map(m => {
                const fresh = enriched.find(e => e.id === m.id);
                return fresh ? { ...m, curator: fresh.curator } : m;
              }));
            }
          });

          // B. Parallel Social Fetch (Populates Likes/Zaps)
          nostrService.fetchSocialStats(movies, (updates: Map<string, any>) => {
            if (!isCancelled) {
              setMovies(current => current.map(m => {
                const stats = updates.get(m.id);
                if (!stats) return m;
                // Monotonic Merge: Only update if new stats are better or same
                return {
                  ...m,
                  likes: Math.max(m.likes || 0, stats.likes),
                  zapAmount: Math.max(m.zapAmount || 0, stats.zapAmount),
                  userReaction: stats.userReaction || m.userReaction
                };
              }));
            }
          }, pubkey || undefined);
        }

        // 2. PHASE 2: Incremental Scan for NEW Movies
        // Only fetch movies if sources changed or we have none, OR as a periodic refresh
        const needsMoreMovies = currentSourcesJson !== lastSourcesRef.value || movies.length === 0;
        const isBackgroundRefresh = movies.length > 0;

        if (needsMoreMovies || isBackgroundRefresh) {
          if (movies.length === 0) setLoading(true);
          else setBackgroundUpdating(true);

          let sinceTimestamp: number | undefined = undefined;

          // CRITICAL: Determine if we can do an incremental sync
          // 1. We must have movies in cache
          // 2. Either it's the first run (boot) OR the sources haven't changed since last run
          const isBoot = lastSourcesRef.value === '';
          const sourcesChanged = !isBoot && currentSourcesJson !== lastSourcesRef.value;

          if (movies.length > 0 && !sourcesChanged) {
            sinceTimestamp = Math.max(...movies.map(m => m.createdAt || 0));
            console.log(`[LoadData] Incremental update: checking for movies since ${new Date(sinceTimestamp * 1000).toLocaleString()} (isBoot: ${isBoot})`);
          } else {
            console.log(`[LoadData] Full scan: fetching complete history for curators. (Reason: ${movies.length === 0 ? 'No cache' : 'Sources changed'})`);
          }

          const newMovies = await nostrService.fetchMovies(enabledNpubs, sinceTimestamp);
          if (isCancelled) return;

          if (newMovies.length > 0) {
            console.log(`[LoadData] Received ${newMovies.length} movies from network.`);
            const enrichedNew = await nostrService.enrichMoviesWithProfiles(newMovies);

            setMovies(current => {
              const existingIds = new Set(current.map(m => m.id));
              const uniqueNew = enrichedNew.filter(m => !existingIds.has(m.id));
              if (uniqueNew.length === 0) return current;
              return [...uniqueNew, ...current];
            });

            // Validate and fetch stats for new items ONLY
            validateMoviesInBackground(enrichedNew);
            nostrService.fetchSocialStats(enrichedNew, (updates: Map<string, any>) => {
              if (!isCancelled) {
                setMovies(current => current.map(m => {
                  const stats = updates.get(m.id);
                  if (!stats) return m;
                  return {
                    ...m,
                    likes: Math.max(m.likes || 0, stats.likes),
                    zapAmount: Math.max(m.zapAmount || 0, stats.zapAmount),
                    userReaction: stats.userReaction || m.userReaction
                  };
                }));
              }
            }, pubkey || undefined);
          } else {
            console.log(`[LoadData] No new movies found.`);
            if (movies.length === 0) setMovies([]);
          }

          setLoading(false);
          setBackgroundUpdating(false);
          lastSourcesRef.value = currentSourcesJson;
        }

      } catch (e) {
        console.error("Failed to fetch movies", e);
        if (!isCancelled) setLoading(false);
      }
    };
    loadData();
    return () => { isCancelled = true; };
  }, [sources, pubkey]);

  // 3. Persist to cache whenever movies update (but strip social data)
  useEffect(() => {
    if (movies.length > 0) {
      // Cache everything including social stats
      const cacheable = movies;
      localStorage.setItem('movie_archive_data_v2', JSON.stringify(cacheable));
    }
  }, [movies]);

  const handleUpdateSources = (newSources: Source[]) => {
    setSources(newSources);
    localStorage.setItem('movie_archive_npubs', JSON.stringify(newSources));
  };

  const validateMoviesInBackground = async (candidates: Movie[]) => {
    if (candidates.length === 0) return;
    setIsValidating(true);

    // Lazy validation: Process in small chunks with delays to avoid bandwidth spikes
    const BATCH_SIZE = 2;
    const DELAY_BETWEEN_BATCHES = 1000;
    const invalidIds = new Set<string>();

    for (let i = 0; i < candidates.length; i += BATCH_SIZE) {
      const batch = candidates.slice(i, i + BATCH_SIZE);
      const results = await Promise.all(batch.map(async (m) => {
        const reachable = await nostrService.checkAccessibility(m);
        return { id: m.id, reachable };
      }));

      const batchInvalid = results.filter(r => !r.reachable).map(r => r.id);
      if (batchInvalid.length > 0) {
        batchInvalid.forEach(id => invalidIds.add(id));
        setMovies(currentMovies => currentMovies.filter(m => !invalidIds.has(m.id)));
      }

      if (i + BATCH_SIZE < candidates.length) {
        await new Promise(resolve => setTimeout(resolve, DELAY_BETWEEN_BATCHES));
      }
    }
    setIsValidating(false);
  };

  const allGenres = useMemo(() => {
    const enabledPubkeys = new Set(
      sources.filter(s => s.enabled).map(s => {
        try { return nostrService.getPubkeys([s.npub])[0]; } catch (e) { return ''; }
      })
    );

    const counts: Record<string, number> = {};
    movies.forEach(m => {
      if (enabledPubkeys.has(m.pubkey)) {
        m.genres.forEach(g => {
          counts[g] = (counts[g] || 0) + 1;
        });
      }
    });
    return Object.keys(counts)
      .filter(genre => counts[genre] > 3)
      .sort();
  }, [movies, sources]);

  const filteredMovies = useMemo(() => {
    const enabledPubkeys = new Set(
      sources.filter(s => s.enabled).map(s => {
        try { return nostrService.getPubkeys([s.npub])[0]; } catch (e) { return ''; }
      })
    );

    return movies
      .filter(movie => {
        const matchesSource = enabledPubkeys.has(movie.pubkey);
        const matchesGenre = selectedGenre === 'All' || movie.genres.includes(selectedGenre);
        const matchesSearch = movie.title.toLowerCase().includes(searchQuery.toLowerCase());
        return matchesSource && matchesGenre && matchesSearch;
      })
      .sort((a, b) => {
        if (sortBy === 'alphabetical') {
          return a.title.localeCompare(b.title);
        } else if (sortBy === 'releaseYear') {
          const yearA = parseInt(a.year);
          const yearB = parseInt(b.year);
          if (isNaN(yearA) && isNaN(yearB)) return a.title.localeCompare(b.title);
          if (isNaN(yearA)) return 1;
          if (isNaN(yearB)) return -1;
          return yearB - yearA || a.title.localeCompare(b.title);
        } else if (sortBy === 'likes') {
          return (b.likes || 0) - (a.likes || 0) || a.title.localeCompare(b.title);
        } else if (sortBy === 'zaps') {
          return (b.zapAmount || 0) - (a.zapAmount || 0) || a.title.localeCompare(b.title);
        } else {
          return b.createdAt - a.createdAt;
        }
      });
  }, [movies, selectedGenre, searchQuery, sortBy, sources]);

  return {
    movies,
    loading,
    backgroundUpdating, // Export for UI usage
    selectedGenre, setSelectedGenre, searchQuery, setSearchQuery, showZapModal, setShowZapModal, sortBy, setSortBy, isSearchVisible, setIsSearchVisible, showSettings, setShowSettings, isValidating, sources, handleUpdateSources, allGenres, filteredMovies
  };
}

// Inner App Component (UI)
function InnerApp() {
  const { pubkey, login, logout, isExtensionAvailable } = useNostrAuth();
  const { loading, backgroundUpdating, selectedGenre, setSelectedGenre, searchQuery, setSearchQuery, showZapModal, setShowZapModal, sortBy, setSortBy, isSearchVisible, setIsSearchVisible, showSettings, setShowSettings, isValidating, sources, handleUpdateSources, allGenres, filteredMovies } = useAppLogic(pubkey);
  const [userProfile, setUserProfile] = useState<{ picture?: string, name?: string } | null>(null);

  useEffect(() => {
    if (pubkey) {
      nostrService.fetchProfile(pubkey).then(profile => {
        if (profile) setUserProfile(profile);
      });
    } else {
      setUserProfile(null);
    }
  }, [pubkey]);

  const handleLogout = () => {
    if (window.confirm("Are you sure you want to log out?")) {
      logout();
    }
  };

  return (
    <div className="min-h-screen bg-[#050505] text-white font-sans selection:bg-cyan-500/30">
      {/* Background Ambient Glow */}
      <div className="fixed top-0 left-0 w-full h-full overflow-hidden -z-10 pointer-events-none">
        <div className="absolute -top-[20%] -left-[10%] w-[50%] h-[50%] bg-purple-900/20 rounded-full blur-[120px]" />
        <div className="absolute -bottom-[20%] -right-[10%] w-[50%] h-[50%] bg-cyan-900/10 rounded-full blur-[120px]" />
      </div>

      <header className="sticky top-0 z-40 w-full backdrop-blur-xl bg-black/50 border-b border-white/5">
        <div className="container mx-auto px-6 py-4 flex flex-col md:flex-row items-center justify-between gap-4">
          <div className="flex items-center gap-3 group cursor-pointer" onClick={() => { setSelectedGenre('All'); setSearchQuery(''); }}>
            <div className="p-2 rounded-lg bg-gradient-to-tr from-cyan-400 to-blue-500 shadow-lg shadow-cyan-500/20 group-hover:shadow-cyan-500/40 transition-shadow">
              <Film className="text-black" size={24} />
            </div>
            <h1 className="text-2xl font-bold tracking-tight text-white group-hover:text-cyan-400 transition-colors">
              Movie Archive
            </h1>
          </div>

          <div className="flex items-center gap-4 w-full md:w-auto">

            {/* Genre Dropdown */}
            <div className="relative group flex-1 md:flex-none">
              <Filter className="absolute left-3 top-1/2 -translate-y-1/2 text-gray-500 group-hover:text-cyan-400 transition-colors pointer-events-none" size={16} />
              <select
                value={selectedGenre}
                onChange={(e) => setSelectedGenre(e.target.value)}
                className="w-full bg-white/5 border border-white/10 text-white text-sm rounded-full py-2.5 pl-10 pr-10 outline-none cursor-pointer hover:bg-white/10 transition-all appearance-none focus:ring-2 focus:ring-cyan-500/50"
              >
                <option value="All" className="bg-gray-900 text-white">All Genres</option>
                {allGenres.map(genre => (
                  <option key={genre} value={genre} className="bg-gray-900 text-white capitalize">
                    {genre}
                  </option>
                ))}
              </select>
              <ChevronDown className="absolute right-3 top-1/2 -translate-y-1/2 text-gray-500 pointer-events-none" size={14} />
            </div>

            {/* Sort Dropdown */}
            <div className="relative group flex-1 md:flex-none">
              {sortBy === 'uploadDate' && <Clock className="absolute left-3 top-1/2 -translate-y-1/2 text-gray-500 group-hover:text-cyan-400 transition-colors pointer-events-none" size={16} />}
              {sortBy === 'alphabetical' && <ArrowDownAZ className="absolute left-3 top-1/2 -translate-y-1/2 text-gray-500 group-hover:text-cyan-400 transition-colors pointer-events-none" size={16} />}
              {sortBy === 'releaseYear' && <Calendar className="absolute left-3 top-1/2 -translate-y-1/2 text-gray-500 group-hover:text-cyan-400 transition-colors pointer-events-none" size={16} />}
              {sortBy === 'likes' && <Heart className="absolute left-3 top-1/2 -translate-y-1/2 text-gray-500 group-hover:text-cyan-400 transition-colors pointer-events-none" size={16} />}
              {sortBy === 'zaps' && <Zap className="absolute left-3 top-1/2 -translate-y-1/2 text-gray-500 group-hover:text-cyan-400 transition-colors pointer-events-none" size={16} />}

              <select
                value={sortBy}
                onChange={(e) => setSortBy(e.target.value as SortOption)}
                className="w-full bg-white/5 border border-white/10 text-white text-sm rounded-full py-2.5 pl-10 pr-10 outline-none cursor-pointer hover:bg-white/10 transition-all appearance-none focus:ring-2 focus:ring-cyan-500/50"
              >
                <option value="uploadDate" className="bg-gray-900 text-white">Latest</option>
                <option value="alphabetical" className="bg-gray-900 text-white">A-Z</option>
                <option value="releaseYear" className="bg-gray-900 text-white">Year</option>
                <option value="likes" className="bg-gray-900 text-white">Most Likes</option>
                <option value="zaps" className="bg-gray-900 text-white">Most Zaps</option>
              </select>
              <ChevronDown className="absolute right-3 top-1/2 -translate-y-1/2 text-gray-500 pointer-events-none" size={14} />
            </div>

            {/* Login / Profile Button */}
            {pubkey ? (
              <div className="flex items-center gap-2 pl-2">
                <div
                  className="w-10 h-10 rounded-full bg-gradient-to-tr from-purple-500 to-cyan-500 p-[1px] cursor-pointer group relative"
                  title={`Logged in as ${userProfile?.name || 'User'}`}
                  onClick={handleLogout}
                >
                  <div className="w-full h-full rounded-full bg-black flex items-center justify-center overflow-hidden">
                    <img
                      src={userProfile?.picture || `https://robohash.org/${pubkey}?set=set4&bgset=bg2`}
                      alt="User"
                      className="w-full h-full object-cover opacity-80 group-hover:opacity-100 transition-opacity"
                    />
                  </div>
                  <div className="absolute inset-0 flex items-center justify-center bg-black/60 opacity-0 group-hover:opacity-100 transition-opacity rounded-full">
                    <LogOut size={16} className="text-white" />
                  </div>
                </div>
              </div>
            ) : (
              <button
                onClick={login}
                disabled={!isExtensionAvailable}
                className="flex items-center gap-2 px-4 py-2.5 rounded-full bg-white/5 border border-white/10 text-gray-300 hover:text-white hover:bg-white/10 transition-all hover:border-cyan-500/30 disabled:opacity-50 disabled:cursor-not-allowed"
                title={isExtensionAvailable ? "Login with Nostr" : "Nostr Extension Required"}
              >
                <User size={18} />
                <span className="hidden sm:inline text-sm font-medium">Login</span>
              </button>
            )}

            {/* Settings Button */}
            <button
              onClick={() => setShowSettings(true)}
              className="p-2.5 rounded-full bg-white/5 border border-white/10 text-gray-400 hover:text-white hover:bg-white/10 transition-all group"
              title="Settings"
            >
              <Settings size={20} className="group-hover:rotate-45 transition-transform duration-500" />
            </button>

            {/* Lightning Zap Button (Global) */}
            <button
              onClick={() => setShowZapModal(true)}
              className="flex items-center gap-2 px-4 py-2.5 rounded-full bg-yellow-500/10 border border-yellow-500/20 text-yellow-500 hover:bg-yellow-500/20 transition-all font-bold text-sm shadow-lg shadow-yellow-500/5 group"
            >
              <Zap size={18} className="group-hover:scale-110 transition-transform" />
              <span className="hidden sm:inline italic">Zap</span>
            </button>
          </div>
        </div>
      </header>

      <main className="container mx-auto px-6 py-12">
        {loading ? (
          <div className="flex flex-col items-center justify-center py-32 space-y-4">
            <Loader2 className="animate-spin text-cyan-400" size={48} />
            <p className="text-gray-400 animate-pulse">Loading Movie Archive</p>
          </div>
        ) : (
          <>
            <div className="mb-8 flex items-end justify-between">
              <h2 className="text-xl font-bold text-white flex items-center gap-2">
                {selectedGenre === 'All' ? 'All Movies' : <span className="capitalize">{selectedGenre}</span>}
                <span className="text-gray-500 text-sm font-normal">({filteredMovies.length})</span>
                {backgroundUpdating && (
                  <div className="flex items-center gap-1 text-xs text-cyan-400/80 animate-pulse ml-2">
                    <Loader2 size={12} className="animate-spin" />
                    <span>Updating...</span>
                  </div>
                )}
                {isValidating && (
                  <span className="ml-3 inline-flex items-center text-cyan-500 bg-cyan-500/10 p-1 rounded-full">
                    <Loader2 size={12} className="animate-spin" />
                  </span>
                )}
              </h2>
            </div>

            {filteredMovies.length > 0 ? (
              <div className="grid grid-cols-2 sm:grid-cols-3 md:grid-cols-4 lg:grid-cols-6 xl:grid-cols-8 gap-y-10 gap-x-6">
                {filteredMovies.map(movie => (
                  <MovieCard key={movie.id} movie={movie} />
                ))}
              </div>
            ) : (
              <div className="text-center py-20">
                <p className="text-gray-500 text-lg">No movies found matching your criteria.</p>
                <button
                  onClick={() => { setSelectedGenre('All'); setSearchQuery(''); }}
                  className="mt-4 text-cyan-400 hover:underline hover:text-cyan-300"
                >
                  Clear filters
                </button>
              </div>
            )}
          </>
        )}
      </main>

      {/* Floating Search Button */}
      <div className="fixed bottom-8 left-8 z-50 flex items-center">
        <div className={`flex items-center bg-black/40 backdrop-blur-2xl border border-white/10 rounded-full transition-all duration-300 ease-out overflow-hidden ${isSearchVisible ? 'w-64 px-4 py-2 opacity-100' : 'w-0 px-0 py-0 opacity-0 pointer-events-none'}`}>
          <Search className="text-gray-400 mr-2 flex-shrink-0" size={18} />
          <input
            type="text"
            placeholder="Search movies..."
            value={searchQuery}
            onChange={(e) => setSearchQuery(e.target.value)}
            onBlur={() => !searchQuery && setIsSearchVisible(false)}
            autoFocus
            className="bg-transparent border-none text-white text-sm focus:outline-none w-full placeholder:text-gray-600"
          />
        </div>
        <button
          onClick={() => setIsSearchVisible(!isSearchVisible)}
          className={`ml-3 p-4 rounded-full bg-gradient-to-tr from-cyan-400 to-blue-500 shadow-xl shadow-cyan-500/20 hover:shadow-cyan-500/40 hover:scale-105 active:scale-95 transition-all group ${isSearchVisible ? 'rotate-90' : 'rotate-0'}`}
          title="Search Movies"
        >
          <Search className="text-black group-hover:scale-110 transition-transform" size={24} />
        </button>
      </div>

      {/* Settings Modal */}
      {showSettings && (
        <SettingsModal
          sources={sources}
          onClose={() => setShowSettings(false)}
          onUpdate={handleUpdateSources}
        />
      )}

      {/* Lightning Zap Modal */}
      {showZapModal && (
        <LightningZap
          onClose={() => setShowZapModal(false)}
          lnAddress="stilteddinghy70@walletofsatoshi.com"
        />
      )}
    </div>
  );
}

function App() {
  return (
    <NostrAuthProvider>
      <InnerApp />
    </NostrAuthProvider>
  );
}

export default App;

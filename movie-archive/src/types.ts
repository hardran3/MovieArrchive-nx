export interface CuratorProfile {
    name?: string;
    picture?: string;
    lud16?: string; // Lightning Address
    about?: string;
}

export interface Movie {
    id: string; // Event ID
    title: string;
    year: string;
    coverImage: string;
    videoUrl: string;
    videoType?: 'file' | 'youtube';
    genres: string[];
    createdAt: number;
    pubkey: string;
    curator?: CuratorProfile;
    likes?: number;
    zapAmount?: number;
    userReaction?: string;
}

export type SortOption = 'alphabetical' | 'releaseYear' | 'uploadDate' | 'likes' | 'zaps';

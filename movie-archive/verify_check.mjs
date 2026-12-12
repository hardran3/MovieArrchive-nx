const url = 'https://archive.org/download/2010-the-year-we-make-contact-1984/2010%20The%20Year%20We%20Make%20Contact%201984.mp4';

async function checkUrl(url) {
    console.log(`Checking URL: ${url}`);
    try {
        // Try HEAD request first as it is lightweight
        const response = await fetch(url, {
            method: 'HEAD',
            headers: { 'Accept': '*/*' }
        });

        // Definitive success
        if (response.ok) {
            const contentType = response.headers.get('content-type');
            if (contentType && contentType.toLowerCase().includes('text/html')) {
                console.log("Returned 200 OK but Content-Type is text/html -> INACCESSIBLE");
                return false;
            }
            console.log("Returned 200 OK and valid Content-Type -> ACCESSIBLE");
            return true;
        }

        // Definitive dead link
        if (response.status === 404) {
            console.log("Returned 404 -> INACCESSIBLE");
            return false;
        }

        console.log(`HEAD returned ${response.status}. Trying GET...`);

        if (response.status === 405 || response.status === 403) {
            try {
                const getResponse = await fetch(url, {
                    method: 'GET',
                    headers: { 'Range': 'bytes=0-0' }
                });

                // If GET also says 403 or 404, it's definitely not valid for us
                if (getResponse.status === 404 || getResponse.status === 403) {
                    console.log(`GET returned ${getResponse.status} -> INACCESSIBLE`);
                    return false;
                }

                // If we get a success code (200/206), check content type
                if (getResponse.ok) {
                    const contentType = getResponse.headers.get('content-type');
                    console.log(`GET Content-Type: ${contentType}`);
                    if (contentType && contentType.toLowerCase().includes('text/html')) {
                        console.log("GET Content-Type is text/html -> INACCESSIBLE");
                        return false;
                    }
                    console.log("GET OK and valid Content-Type -> ACCESSIBLE");
                    return true;
                }

                console.log(`GET returned ${getResponse.status} -> ACCESSIBLE (Fallback)`);
                return true;
            } catch (e) {
                console.log("GET failed (CORS?) -> ACCESSIBLE (Fallback)");
                return true;
            }
        }

        console.log(`HEAD returned ${response.status} (other) -> ACCESSIBLE (Fallback)`);
        return true;
    } catch (e) {
        console.log("HEAD failed (Network?) -> ACCESSIBLE (Fallback)");
        return true;
    }
}

checkUrl(url);

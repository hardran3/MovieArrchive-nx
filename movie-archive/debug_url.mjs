const url = 'https://archive.org/download/2010-the-year-we-make-contact-1984/2010%20The%20Year%20We%20Make%20Contact%201984.mp4';

async function checkUrl() {
    console.log(`Checking URL: ${url}`);
    try {
        console.log('--- HEAD REQUEST ---');
        const response = await fetch(url, {
            method: 'HEAD',
            headers: { 'Accept': '*/*' }
        });

        console.log(`Status: ${response.status} ${response.statusText}`);
        console.log('Headers:', Object.fromEntries(response.headers));

        if (response.ok) {
            console.log('HEAD returned OK -> Logic considers this ACCESSIBLE.');
        } else {
            console.log(`HEAD failed (${response.status}).`);
            if (response.status === 405 || response.status === 403) {
                console.log('--- GET REQUEST (Range: bytes=0-0) ---');
                try {
                    const getResponse = await fetch(url, {
                        method: 'GET',
                        headers: { 'Range': 'bytes=0-0' }
                    });
                    console.log(`GET Status: ${getResponse.status} ${getResponse.statusText}`);
                    console.log('GET Headers:', Object.fromEntries(getResponse.headers));

                    if (getResponse.status === 404) {
                        console.log('GET returned 404 -> Logic considers this INACCESSIBLE.');
                    } else {
                        console.log('GET returned non-404 -> Logic considers this ACCESSIBLE.');
                    }
                } catch (e) {
                    console.log('GET threw error -> Logic considers this ACCESSIBLE (fallback).');
                    console.error(e);
                }
            } else if (response.status === 404) {
                console.log('HEAD returned 404 -> Logic considers this INACCESSIBLE.');
            } else {
                console.log('HEAD returned other error -> Logic considers this ACCESSIBLE (fallback).');
            }
        }

    } catch (e) {
        console.log('HEAD threw error -> Logic considers this ACCESSIBLE (fallback).');
        console.error(e);
    }
}

checkUrl();

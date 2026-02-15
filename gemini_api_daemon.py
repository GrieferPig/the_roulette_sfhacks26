import os
import base64
import io
import json
from fastapi import FastAPI, HTTPException
from fastapi.responses import HTMLResponse
from pydantic import BaseModel, Field
from google import genai
from google.genai import types
from PIL import Image

# init the app
app = FastAPI()

# Store last processed data for monitoring
last_processed_data = {
    "image_base64": None,
    "response": None
}

# init gemini client (don't forget ur env var GEMINI_API_KEY)
client = genai.Client(api_key=os.environ.get("GEMINI_API_KEY"))

# --- Pydantic Models ---

# 1. The Output Structure (what Gemini fills out)
class EwasteAnalysis(BaseModel):
    is_valid_part: bool
    part_name: str
    condition_assessment: str
    use_cases: str

# 2. The Request Body (what u send)
class EwasteRequest(BaseModel):
    bin_id: int
    image_base64: str = Field(..., description="Base64 encoded JPEG string")

# 3. The Final Response (what u get back)
class APIResponse(EwasteAnalysis):
    status: int = Field(..., description="1 = success, 0 = failure")
    bin_id: int

# --- Helper ---
def decode_image(b64_string: str) -> Image.Image:
    try:
        # clean up header if present (e.g., "data:image/jpeg;base64,...")
        if "," in b64_string:
            b64_string = b64_string.split(",")[1]
        
        image_data = base64.b64decode(b64_string)
        return Image.open(io.BytesIO(image_data))
    except Exception:
        raise HTTPException(status_code=400, detail="Invalid Base64 Image")

# --- Endpoint ---
@app.post("/check_ewaste", response_model=APIResponse)
async def check_ewaste(request: EwasteRequest):
    try:
        # 1. Decode the image
        img = decode_image(request.image_base64)

        # 2. Ask Gemini 3 Flash
        # We prompt it to fill out the 'EwasteAnalysis' schema
        response = client.models.generate_content(
            model="gemini-3-flash-preview", # or gemini-3-flash-preview if available
            contents=[
                img,
                "Analyze this e-waste. Be strict. Is it trash or a treasure? Ignore the background, focus on the item. Fill out the schema with accurate details. If unsure, guess based on common e-waste items. Be concise but informative."
            ],
            config=types.GenerateContentConfig(
                response_mime_type="application/json",
                response_schema=EwasteAnalysis,
                thinking_config=types.ThinkingConfig(
                    thinking_level="LOW",
                ),
                media_resolution="MEDIA_RESOLUTION_HIGH",
            ),
        )

        # 3. Extract the structured data
        # 'response.parsed' automatically maps the JSON to our Pydantic model
        analysis: EwasteAnalysis = response.parsed

        if not analysis:
            raise ValueError("Model returned empty analysis")

        # 4. Return merged result
        result = APIResponse(
            status=1,
            bin_id=request.bin_id,
            **analysis.model_dump()
        )

        global last_processed_data
        last_processed_data["image_base64"] = request.image_base64
        last_processed_data["response"] = result.model_dump()

        return result

    except Exception as e:
        # if it crashes, return failure status (or 500 if u prefer hard errors)
        print(f"Error processing bin {request.bin_id}: {e}")
        return APIResponse(
            status=0,
            bin_id=request.bin_id,
            is_valid_part=False,
            part_name="Error",
            condition_assessment=str(e),
            use_cases="Manual Check Required"
        )

# --- Monitor Endpoint ---
@app.get("/monitor", response_class=HTMLResponse)
async def monitor_page():
    if not last_processed_data.get("image_base64"):
        return """
        <html>
            <head><meta http-equiv="refresh" content="5"></head>
            <body style="font-family: sans-serif; text-align: center; padding-top: 50px;">
                <h1>No e-waste processed yet...</h1>
                <p>Waiting for data.</p>
            </body>
        </html>
        """

    b64_str = last_processed_data['image_base64']
    # ensure proper data uri prefix
    img_src = b64_str if b64_str.startswith("data:image") else f"data:image/jpeg;base64,{b64_str}"
    
    json_resp = json.dumps(last_processed_data["response"], indent=2)

    return f"""
    <html>
        <head>
            <title>E-Waste Monitor</title>
            <meta http-equiv="refresh" content="2">
            <style>
                body {{ font-family: sans-serif; padding: 20px; background-color: #f0f2f5; }}
                h1 {{ color: #333; }}
                .container {{ display: flex; flex-wrap: wrap; gap: 20px; margin-top: 20px; }}
                .card {{ 
                    background: white; 
                    padding: 20px; 
                    border-radius: 8px; 
                    box-shadow: 0 2px 5px rgba(0,0,0,0.1); 
                    flex: 1;
                    min-width: 300px;
                }}
                img {{ max-width: 100%; height: auto; border-radius: 4px; border: 1px solid #ddd; }}
                pre {{ background: #2d2d2d; color: #f8f8f2; padding: 15px; border-radius: 5px; overflow-x: auto; }}
                .status-badge {{
                    display: inline-block;
                    padding: 5px 10px;
                    border-radius: 15px;
                    background-color: #e3f2fd;
                    color: #1565c0;
                    font-weight: bold;
                    margin-bottom: 10px;
                }}
            </style>
        </head>
        <body>
            <h1>🏭 E-Waste Analysis Monitor</h1>
            <div class="status-badge">Live Updates Active (2s)</div>
            
            <div class="container">
                <div class="card">
                    <h2>Received Image</h2>
                    <img src="{img_src}" alt="Analyzed Item" />
                </div>
                <div class="card">
                    <h2>Gemini Analysis</h2>
                    <pre>{json_resp}</pre>
                </div>
            </div>
        </body>
    </html>
    """

# run with: uvicorn main:app --reload

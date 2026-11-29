#
# Deploy latex service for Ipe
#

podman build -t ipe-web:local .

TAG=$(date +%Y%m%d-%H%M%S)
IMAGE=europe-west3-docker.pkg.dev/ipe-web-438811/ipe-web/ipe-web:$TAG

podman tag ipe-web:local "$IMAGE"

gcloud auth print-access-token | \
    podman login -u oauth2accesstoken \
	   --password-stdin https://europe-west3-docker.pkg.dev

podman push "$IMAGE"

gcloud run deploy ipe-web \
  --project ipe-web-438811 \
  --image "$IMAGE" \
  --region europe-west3 \
  --allow-unauthenticated \
  --memory=1Gi \
  --cpu=1 \
  --concurrency=4 \
  --timeout=120 \
  --max-instances=1

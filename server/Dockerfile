FROM python:3.13-slim

WORKDIR /app

COPY app.py messages.py planner.py index.html sillcat.html widget.html scene.js sillcat-window.js sillcat-draw.js icon.png sillcat.jso[n] sillcat.ap[k] ./

RUN mkdir -p /data && chown 1000:1000 /data

USER 1000:1000

ENV PYTHONUNBUFFERED=1

EXPOSE 8788 8789

CMD ["python", "app.py"]
